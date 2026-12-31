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


def promotion_plan(directory):
    """Read only the destination tags from Bake and bind them to verified digests."""
    bake = ["docker", "buildx", "bake", "-f", "docker/docker-bake.hcl", "--print"]
    targets = json.loads(subprocess.check_output([*bake, *IMAGES]))["target"]
    plan = {}
    for image in IMAGES:
        digest = (directory / f"{image}.digest").read_text().strip()
        if not re.fullmatch(r"sha256:[a-f0-9]{64}", digest):
            raise ValueError(f"Invalid digest for {image}")
        repo = os.environ["REGISTRY"] + image
        tags = targets[image]["tags"]
        if not tags or any(tag.rpartition(":")[0] != repo for tag in tags):
            raise ValueError(f"Unexpected tags for {image}: {tags}")
        plan[f"{repo}@{digest}"] = tags
    return plan


def promote(plan):
    """Check the whole batch before changing any tag, then copy each manifest."""
    for source in plan:
        subprocess.run(
            [*IMAGETOOLS, "inspect", "--raw", source],
            stdout=subprocess.DEVNULL,
            check=True,
        )

    if os.environ["BUILD_MODE"] == "master":
        endpoint = f"repos/{os.environ['GITHUB_REPOSITORY']}/commits/master"
        tip = subprocess.check_output(
            ["gh", "api", endpoint, "--jq", ".sha"], text=True
        ).strip()
        if tip != os.environ["CLOVER2_GIT_HASH"]:
            print("Skipping superseded master build")
            return

    with tempfile.TemporaryDirectory() as tmp:
        for source, tags in plan.items():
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
            subprocess.run([*command, source], check=True)
            descriptor = json.loads(metadata.read_text())["containerimage.descriptor"]
            if descriptor["digest"] != source.partition("@")[2]:
                raise RuntimeError(f"Digest changed during promotion of {source}")
            print(f"{source} -> {', '.join(tags)}", flush=True)


if __name__ == "__main__":
    promote(promotion_plan(Path(sys.argv[1])))
