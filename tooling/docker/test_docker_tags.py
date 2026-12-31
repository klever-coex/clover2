"""Check Docker promotion without a Docker daemon or registry credentials."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tooling.docker.promote import IMAGES, promote, promotion_plan


class BakeTest(unittest.TestCase):
    """Verify tags and digests using the actual Bake configuration."""

    def setUp(self):
        """Provide the three digest artifacts normally produced by Verify."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.directory = Path(tmp.name)
        self.sources = []
        for image, char in zip(IMAGES, "123", strict=True):
            digest = "sha256:" + char * 64
            (self.directory / f"{image}.digest").write_text(digest + "\n")
            self.sources.append(f"example.org/{image}@{digest}")
        env = patch.dict(
            os.environ,
            BUILD_MODE="master",
            CLOVER2_VERSION="0.4.0-dev.1+gabcdef0",
            CLOVER2_GIT_HASH="a" * 40,
            SOURCE_DATE_EPOCH="1798633320",  # 2026-12-30 12:22 UTC
            REGISTRY="example.org/",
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
                {"dev", "dev-" + "a" * 40, "26.12.30-1222"},
            ),
            ("maintenance", "0.2.3", {"0.2.3", "0.2"}),
            ("release", "0.3.0", {"0.3.0", "0.3", "stable", "latest"}),
            ("pre-release", "0.3.0-rc.1", {"0.3.0-rc.1", "pre-release"}),
        ]:
            with self.subTest(mode=mode):
                os.environ.update(BUILD_MODE=mode, CLOVER2_VERSION=version)
                plan = promotion_plan(self.directory)
                self.assertCountEqual(plan, self.sources)
                for source, destinations in plan.items():
                    repo = source.partition("@")[0]
                    self.assertCountEqual(
                        destinations, [f"{repo}:{tag}" for tag in tags | {"aaaaaaa"}]
                    )

    def test_missing_or_invalid_digest(self):
        """Reject incomplete artifacts and mutable references."""
        path = self.directory / "clover2-ros.digest"
        path.unlink()
        with self.assertRaises(FileNotFoundError):
            promotion_plan(self.directory)
        path.write_text("ci-123-1")
        with self.assertRaises(ValueError):
            promotion_plan(self.directory)

    def test_missing_manifest(self):
        """Do not tag anything if the last manifest is missing."""
        plan = promotion_plan(self.directory)
        with patch("subprocess.run") as run:
            run.side_effect = [None, None, subprocess.CalledProcessError(1, "inspect")]
            with self.assertRaises(subprocess.CalledProcessError):
                promote(plan)
            self.assertEqual(
                [c.args[0][3] for c in run.call_args_list], ["inspect"] * 3
            )

    def test_superseded_master(self):
        """Do not move dev backwards after a newer commit arrives."""
        plan = promotion_plan(self.directory)
        with (
            patch("subprocess.run") as run,
            patch("subprocess.check_output", return_value="b" * 40),
        ):
            promote(plan)
            self.assertEqual(
                [c.args[0][3] for c in run.call_args_list], ["inspect"] * 3
            )
