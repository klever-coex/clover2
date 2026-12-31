# Choosing a Clover2 version

GitHub uses tags such as `v0.3.0`. The matching Docker tag is `0.3.0`.
Version numbers here are examples. Check [GitHub Releases](https://github.com/klever-coex/clover2/releases)
for available versions.

| Docker tag | Contents |
| --- | --- |
| `0.3.0` | A specific stable release |
| `0.3` | Latest patch in the 0.3 series |
| `stable`, `latest` | Current stable release |
| `0.3.0-rc.2` | A specific release candidate |
| `pre-release` | Most recently published candidate |
| `dev`, `dev-<full SHA>` | Builds from master |
| `26.12.30-1222` | Commit time on master (UTC). Flux tracks this tag to update the documentation |

Previously, `latest` tracked master. Switch to `dev` to keep following development.
The first new primary stable release will move `latest` to the stable channel.
For classroom use, pin a specific version.

Run Compose from the repository root to select a version.

```bash
TAG=0.3.0 docker compose -f docker/compose.yaml --profile web-test up
```

The OS builder still uses the short SHA for compatibility. A candidate and the
stable release can share a commit but have different embedded versions.
Record the image digest to reproduce the exact deployment. Check OS image
availability separately from Docker publication.
