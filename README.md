<p align="center">
  <img src="docs/assets/climate-logo.svg" alt="Climate" width="320" />
</p>

<p align="center">Temperature &amp; humidity firmware for ESP32.</p>

<p align="center">
  <a href="https://github.com/mueligo/Climate/actions/workflows/verify.yml"><img alt="CI status" src="https://img.shields.io/github/actions/workflow/status/mueligo/Climate/verify.yml?style=flat-square&labelColor=57606A&color=57606A" /></a>
  <a href="https://github.com/mueligo/Climate/releases"><img alt="Latest release" src="https://img.shields.io/github/v/release/mueligo/Climate?style=flat-square&labelColor=57606A&color=57606A" /></a>
  <a href="LICENSE"><img alt="License: MIT" src="https://img.shields.io/github/license/mueligo/Climate?style=flat-square&labelColor=57606A&color=57606A" /></a>
</p>

<p align="center">
  <a href="https://github.com/mueligo/Climate/releases">Download firmware</a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="docs/protocol.md">Server protocol</a>
</p>

<p align="center">WEMOS LOLIN32 (ESP32, 4 MB) · DHT22 / SHT31</p>

## Features

| Feature | Benefit |
|---|---|
| Offline queue (256 readings) | No data lost when server/Wi-Fi is down |
| Strict HTTPS ACK | Readings deleted only after server confirms |
| Deep-sleep mode | Battery friendly (~64 days on 1000 mAh) |
| Opt-in OTA + rollback | Safe updates, can recover from bad firmware |

## Quick start

```bash
cd firmware
cp platformio.secrets.ini.example platformio.secrets.ini
# edit: Wi-Fi, server URL, API key, device ID
pio run -e lolin32_dht22_alwayson --target upload
```

First boot — provision over serial (115200 baud):

```text
SET ssid your-network
SET password your-password
SET apiKey your-device-key
SET apiUrl https://your-server.example.com/api/v1/telemetry
SET deviceId my-sensor-001
REBOOT
```

> ESP32 cannot reach `localhost` — use LAN IP or public HTTPS.

## Build targets

| Target | Sensor | Mode |
|---|---|---|
| `lolin32_dht22_alwayson` | DHT22 | Always on |
| `lolin32_sht31_alwayson` | SHT31 | Always on |
| `lolin32_dht22_deepsleep` | DHT22 | Battery |
| `lolin32_sht31_deepsleep` | SHT31 | Battery |

## Your server

Implement 3 endpoints — detail in [docs/protocol.md](docs/protocol.md):

```http
POST /api/v1/telemetry
GET  /api/v1/device/config?deviceId=...
POST /api/v1/device/heartbeat
```

## Test

```bash
cd firmware
python test/run_native.py
pio test -e native
```

## Docs

| Doc | Read it for |
|---|---|
| [FIRMWARE_SETUP.md](firmware/FIRMWARE_SETUP.md) | Wiring, secrets, first boot |
| [docs/protocol.md](docs/protocol.md) | Server API contract |

<p align="center">
  <sub>MIT License · <a href="LICENSE">LICENSE</a> · <a href="CONTRIBUTING.md">Contributing</a> · <a href="SECURITY.md">Security</a></sub>
</p>
