"""Check Docker promotion without a Docker daemon or registry credentials."""

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tooling.docker import promote as docker


class BakeTest(unittest.TestCase):
    """Verify tags and digests using the actual Bake configuration."""

    def setUp(self):
        """Provide the six platform digest artifacts produced by Verify."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)
        self.sources = {}
        for i, image in enumerate(docker.IMAGES):
            repo = f"example.org/{image}"
            self.sources[repo] = []
            for j, arch in enumerate(("amd64", "arm64")):
                digest = "sha256:" + str(2 * i + j) * 64
                (self.directory / f"{image}-{arch}.digest").write_text(digest)
                self.sources[repo].append(f"{repo}@{digest}")
        env = patch.dict(
            os.environ,
            BUILD_MODE="master",
            CLOVER2_VERSION="0.4.0-dev.1+gabcdef0",
            CLOVER2_GIT_HASH="a" * 40,
            COMMIT_EPOCH="1798633320",  # 2026-12-30 12:22 UTC
            REGISTRY="example.org/",
            GITHUB_RUN_ID="123",
            GITHUB_RUN_ATTEMPT="2",
            GITHUB_REPOSITORY="example/clover2",
        )
        env.start()
        self.addCleanup(env.stop)

    def test_channels(self):
        """Keep deployment channels and the legacy Armbian alias distinct."""
        for mode, version, tags in [
            (
                "master",
                "0.4.0-dev.1+gabcdef0",
                {"dev", "dev-aaaaaaa", "26.12.30-1222"},
            ),
            ("maintenance", "0.2.3", {"0.2.3", "0.2"}),
            ("release", "0.3.0", {"0.3.0", "0.3", "stable", "latest"}),
            ("pre-release", "0.3.0-rc.1", {"0.3.0-rc.1", "pre-release"}),
        ]:
            with self.subTest(mode=mode):
                os.environ.update(BUILD_MODE=mode, CLOVER2_VERSION=version)
                plan = docker.promotion_plan(self.directory)
                self.assertCountEqual(plan, self.sources)
                for repo, (sources, destinations) in plan.items():
                    self.assertEqual(sources, self.sources[repo])
                    self.assertCountEqual(
                        destinations, [f"{repo}:{tag}" for tag in tags | {"aaaaaaa"}]
                    )

    def test_missing_or_invalid_digest(self):
        """Reject incomplete artifacts and mutable references."""
        path = self.directory / "clover2-ros-arm64.digest"
        path.unlink()
        with self.assertRaises(FileNotFoundError):
            docker.promotion_plan(self.directory)
        path.write_text("ci-123-1")
        with self.assertRaises(ValueError):
            docker.promotion_plan(self.directory)

    def test_platforms(self):
        """Accept BuildKit attestations but reject missing or repeated platforms."""
        amd = {"platform": {"os": "linux", "architecture": "amd64"}}
        arm = {"platform": {"os": "linux", "architecture": "arm64"}}
        attestation = {
            "annotations": {"vnd.docker.reference.type": "attestation-manifest"},
            "platform": {"os": "unknown", "architecture": "unknown"},
        }
        with patch("subprocess.check_output") as inspect:
            inspect.return_value = json.dumps({"manifests": [arm, attestation, amd]})
            docker.check_platforms("index")
            for items in ([amd], [amd, amd], [amd, arm, arm]):
                inspect.return_value = json.dumps({"manifests": items})
                with self.assertRaises(RuntimeError):
                    docker.check_platforms("index")

    def test_publication(self):
        """Tag the exact checked indexes after all architectures pass."""
        plan = docker.promotion_plan(self.directory)
        digests = ["sha256:" + c * 64 for c in "abc"]
        with (
            patch.object(docker, "create_manifest", side_effect=digests * 2) as create,
            patch.object(docker, "check_platforms") as check,
            patch("subprocess.check_output", return_value="a" * 40),
        ):
            docker.promote(plan)
        for i, (repo, (sources, tags)) in enumerate(plan.items()):
            source = f"{repo}@{digests[i]}"
            self.assertEqual(
                create.call_args_list[i].args, (sources, [repo + ":ci-123-2"])
            )
            check.assert_any_call(source)
            self.assertEqual(create.call_args_list[i + 3].args, ([source], tags))

    def test_incomplete_index(self):
        """A failed final index must leave all public tags untouched."""
        plan = docker.promotion_plan(self.directory)
        with (
            patch.object(docker, "create_manifest") as create,
            patch.object(
                docker, "check_platforms", side_effect=[None, None, RuntimeError]
            ),
            self.assertRaises(RuntimeError),
        ):
            docker.promote(plan)
        self.assertEqual(create.call_count, 3)
        for call in create.call_args_list:
            self.assertTrue(call.args[1][0].endswith(":ci-123-2"))

    def test_superseded_master(self):
        """Do not move dev backwards after a newer commit arrives."""
        plan = docker.promotion_plan(self.directory)
        with (
            patch.object(docker, "create_manifest") as create,
            patch.object(docker, "check_platforms"),
            patch("subprocess.check_output", return_value="b" * 40),
        ):
            docker.promote(plan)
        self.assertEqual(create.call_count, 3)
