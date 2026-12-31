"""Check project-specific Docker tags without a Docker daemon."""

import json
import os
import subprocess
import unittest


class BakeTest(unittest.TestCase):
    """Verify the actual publication tags without a Docker daemon."""

    def test_channels(self):
        """Keep deployment channels and the legacy Armbian alias distinct."""
        for mode, version, tags in [
            ("master", "0.4.0-dev.1+gabcdef0", {"dev", "dev-" + "a" * 40}),
            ("maintenance", "0.2.3", {"0.2.3", "0.2"}),
            ("release", "0.3.0", {"0.3.0", "0.3", "stable", "latest"}),
            ("pre-release", "0.3.0-rc.1", {"0.3.0-rc.1", "pre-release"}),
        ]:
            with self.subTest(mode=mode):
                env = dict(
                    os.environ,
                    BUILD_MODE=mode,
                    CLOVER2_VERSION=version,
                    CLOVER2_GIT_HASH="a" * 40,
                    REGISTRY="example.org/",
                )
                output = subprocess.check_output(
                    [
                        "docker",
                        "buildx",
                        "bake",
                        "-f",
                        "docker/docker-bake.hcl",
                        "--print",
                        "ros",
                        "clover2-frontend",
                        "clover2-docs",
                    ],
                    env=env,
                )
                targets = json.loads(output)["target"]
                for name in ("clover2-ros", "clover2-frontend", "clover2-docs"):
                    self.assertEqual(
                        {tag.split(":")[-1] for tag in targets[name]["tags"]},
                        tags | {"aaaaaaa"},
                    )
