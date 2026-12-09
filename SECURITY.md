# Security policy

Climate is firmware designed for local operation. Treat every deployment as
operator-owned infrastructure: the device's serial console is an
administrative interface, and whoever protects the device API key owns the
data path.

## Supported versions

Security fixes target the current `main` branch unless a release branch is created.

## Reporting a vulnerability

Open a private report through GitHub Security Advisories if the repository is public. If advisories are unavailable, contact the maintainer privately before publishing details.

Include:

- affected component: firmware build target, telemetry protocol, OTA, CI workflow, or docs
- reproduction steps
- expected impact
- logs or screenshots with secrets removed

## Deployment requirements

- Use HTTPS with the server's **root** CA pinned in the firmware (`ROOT_CA`); production telemetry must never use the `ALLOW_HTTP` dev opt-in
- Use a long, random, per-device API key — never the placeholder dev key
- Rotate device bearer tokens after exposure (re-provision over the trusted serial console)
- Keep `OTA_TOKEN` separate from the telemetry key; never reuse it
- Do not publish real device API keys, Wi-Fi passwords, or a filled-in `platformio.secrets.ini` / `telemetry_secrets.h`

## Out of scope

- Physical theft of an unattended device (serial access = admin access by design)
- Unpatched operating systems or routers
- Compromise of the operator's own backend (this repo ships no server)
- Sensor calibration drift or enclosure design issues
