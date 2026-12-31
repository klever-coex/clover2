"""Promote staged GHCR manifests from this workflow run without rebuilding."""

import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

IMAGETOOLS = ["docker", "buildx", "imagetools"]
IMAGES = ("clover2-docs", "clover2-frontend", "clover2-ros")
ARCHES = ("amd64", "arm64")


def promotion_plan(directory):
    """Bind the Bake tags to both verified platform digests of each image."""
    bake = ["docker", "buildx", "bake", "-f", "docker/docker-bake.hcl", "--print"]
    targets = json.loads(subprocess.check_output([*bake, *IMAGES]))["target"]
    plan = {}
    for image in IMAGES:
        repo = os.environ["REGISTRY"] + image
        tags = targets[image]["tags"]
        if not tags or any(tag.rpartition(":")[0] != repo for tag in tags):
            raise ValueError(f"Unexpected tags for {image}: {tags}")
        sources = []
        for arch in ARCHES:
            digest = (directory / f"{image}-{arch}.digest").read_text().strip()
            if not re.fullmatch(r"sha256:[a-f0-9]{64}", digest):
                raise ValueError(f"Invalid digest for {image} ({arch})")
            sources.append(f"{repo}@{digest}")
        plan[repo] = (sources, tags)
    return plan


def create_manifest(sources, tags):
    """Return the digest recorded by Buildx when pushing an index or its aliases."""
    with tempfile.TemporaryDirectory() as tmp:
        metadata = Path(tmp) / "manifest.json"
        command = [
            *IMAGETOOLS,
            "create",
            "--prefer-index=false",
            "--metadata-file",
            str(metadata),
        ]
        for tag in tags:
            command.extend(["--tag", tag])
        subprocess.run([*command, *sources], check=True)
        return json.loads(metadata.read_text())["containerimage.descriptor"]["digest"]


def check_platforms(source):
    """Require exactly one Linux image per architecture, excluding attestations."""
    raw = subprocess.check_output([*IMAGETOOLS, "inspect", "--raw", source])
    platforms = []
    for item in json.loads(raw)["manifests"]:
        if (
            item.get("annotations", {}).get("vnd.docker.reference.type")
            == "attestation-manifest"
        ):
            continue
        platform = item["platform"]
        platforms.append(f"{platform['os']}/{platform['architecture']}")
    if sorted(platforms) != [f"linux/{arch}" for arch in ARCHES]:
        raise RuntimeError(f"Unexpected platforms for {source}: {platforms}")


def promote(plan):
    """Assemble and check all three indexes before moving any public tags."""
    stage = f"ci-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}"
    indexes = {}
    for repo, (sources, tags) in plan.items():
        digest = create_manifest(sources, [f"{repo}:{stage}"])
        source = f"{repo}@{digest}"
        check_platforms(source)
        indexes[source] = tags

    if os.environ["BUILD_MODE"] == "master":
        endpoint = f"repos/{os.environ['GITHUB_REPOSITORY']}/commits/master"
        tip = subprocess.check_output(
            ["gh", "api", endpoint, "--jq", ".sha"], text=True
        ).strip()
        if tip != os.environ["CLOVER2_GIT_HASH"]:
            print("Skipping superseded master build")
            return

    for source, tags in indexes.items():
        if create_manifest([source], tags) != source.partition("@")[2]:
            raise RuntimeError(f"Digest changed during promotion of {source}")
        print(f"{source} -> {', '.join(tags)}", flush=True)


if __name__ == "__main__":
    promote(promotion_plan(Path(sys.argv[1])))
