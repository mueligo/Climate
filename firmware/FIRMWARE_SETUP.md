# Firmware setup

Build Climate for LOLIN32, point it at your server, flash it.

## You need

Python 3.9+, PlatformIO 6+, Git. Builds run locally, no account needed.

## 1. Clone

```bash
git clone https://github.com/mueligo/Climate.git
cd Climate/firmware
pip install platformio
```

## 2. Secrets

Option A — `platformio.secrets.ini`:

```bash
cp platformio.secrets.ini.example platformio.secrets.ini
# edit: WIFI_SSID, WIFI_PASSWORD, API_URL, API_KEY, DEVICE_ID
```

Option B — environment variables with the same names, set before `pio run`.

`API_KEY`: long random key per device (32+ chars). Never committed, never
printed by firmware. Your server must accept it — see
[../docs/protocol.md](../docs/protocol.md).

## 3. Build

| Command | Sensor | Mode |
|---|---|---|
| `pio run` | DHT22 (GPIO15) | Always on |
| `pio run -e lolin32_sht31_alwayson` | SHT31 (I2C) | Always on |
| `pio run -e lolin32_dht22_deepsleep` | DHT22 | Battery |
| `pio run -e lolin32_sht31_deepsleep` | SHT31 | Battery |

Wiring — DHT22: DATA → GPIO15, 4.7 kΩ pull-up.
SHT31: SDA → GPIO21, SCL → GPIO22, ADDR → 3V3 (0x44) or GND (0x45).

## 4. Flash

```bash
pio run --target upload
pio device monitor   # 115200 baud
```

First boot — provision over serial:

```text
SET ssid your-network
SET password your-password
SET apiKey your-device-key
SET apiUrl https://your-server.example.com/api/v1/telemetry
SET deviceId my-sensor-001
REBOOT
STATUS
```

`SET` saves to NVS, applies after reboot. `HELP` lists commands.

## 5. Your server

Firmware POSTs to `API_URL`. Format + ACK rules:
[../docs/protocol.md](../docs/protocol.md).

ESP32 cannot reach your laptop `localhost` — use LAN IP (e.g.
`http://192.168.1.11:3000/api/v1/telemetry`, local dev only) or HTTPS.
Wokwi: `http://host.wokwi.internal:3000/api/v1/telemetry`.

## Gotchas

- **HTTPS in production.** Put server **root** CA in `ROOT_CA` (secrets
  header). HTTP needs `#define ALLOW_HTTP 1` — local dev only.
- **OTA is opt-in**: enable in secrets, trigger by serial `OTA <sha256>`.
- **Storage**: fresh partition is not auto-formatted. Only run
  `INIT_STORAGE ERASE_CONFIRM` to deliberately wipe and re-init.

## Custom pins/board

```bash
cp platformio.local.ini.example platformio.local.ini
```

Add build flags there (full list: `src/config/logger_config.h`).

Questions → [GitHub Issues](https://github.com/mueligo/Climate/issues).
