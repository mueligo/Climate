# Contributing to Climate

Thanks for helping improve the firmware. Keep changes small, tested, and
tied to one behavior. This repo is firmware-only — backend work belongs in
your own server implementing [docs/protocol.md](docs/protocol.md).

## Development setup

```sh
pip install platformio
cd firmware
cp platformio.secrets.ini.example platformio.secrets.ini   # fill in, or use env vars
pio run -e lolin32_dht22_alwayson
pio run -e lolin32_dht22_alwayson --target upload
pio device monitor
```

## Checks before a pull request

```sh
cd firmware
python test/run_native.py            # host regressions (Zig on Windows, g++/clang++ elsewhere)
pio test -e native                   # same suite via PlatformIO native
pio run -e lolin32_dht22_alwayson -e lolin32_sht31_alwayson \
        -e lolin32_dht22_deepsleep -e lolin32_sht31_deepsleep
```

Paste the build output in your PR. Host tests are not hardware proof — say
so honestly if you didn't flash physical hardware.

## Pull request expectations

- Describe the problem and the fix
- Include firmware build output for firmware changes
- Add/extend native tests when touching filtering, queue, CRC, retry, or
  wire-protocol code
- Update docs when behavior changes — especially `docs/protocol.md` if you
  touch anything on the wire
- Keep secrets, API keys, and device credentials out of commits

## Code style

- Prefer small modules over large rewrites
- Keep always-on and deep-sleep behavior isolated by build env
- Reliability-sensitive paths (`src/storage/`, `src/telemetry/`) need tests first
- Never weaken the strict ACK, CRC, or TLS checks to make a build pass
