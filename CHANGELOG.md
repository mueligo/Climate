# Changelog

All notable changes to Climate will be documented in this file.

The format follows Keep a Changelog style sections: Added, Changed, Fixed, Security.

## Unreleased

## [2.0.0] - 2026-12-10

First open-source release. Firmware only.

### Changed

- Repository slimmed to **firmware only** for open source: removed the bundled web app (Fastify API + Vue dashboard), Docker setup, and dashboard-era docs/assets. The web app was moved out of this repo (local backup, not published).
- Backend is now bring-your-own-server: the wire contract the firmware speaks is documented in `docs/protocol.md` (telemetry ACK rules, device config, heartbeat, diagnostics).
- CI (`.github/workflows/verify.yml`) is firmware-only and now targets the real PlatformIO environments (`lolin32_dht22_alwayson`, `lolin32_sht31_alwayson`, `lolin32_dht22_deepsleep`, `lolin32_sht31_deepsleep`, `native`); the release job attaches the four firmware binaries (plus SHA256 checksums) to each GitHub release.

### Added

- DHT22 and SHT31 firmware build paths
- Always-on and deep-sleep firmware images
- Security policy, contribution guide, issue templates, pull request template, and MIT license
- `.github/CODEOWNERS` for review routing
- `.github/dependabot.yml` for GitHub Actions updates
- `release-firmware` CI job to publish firmware binaries on release tags

### Security

- Documented responsible disclosure and deployment requirements
