# Climate Firmware

ESP32 firmware for LOLIN32. Reads DHT22 or SHT31, queues readings
offline, sends them to your server over HTTPS.

Setup, wiring, and first-boot serial commands:
[FIRMWARE_SETUP.md](FIRMWARE_SETUP.md).
Server format: [../docs/protocol.md](../docs/protocol.md).

## Build

```bash
cp platformio.secrets.ini.example platformio.secrets.ini
# edit it, then:
pio run -e lolin32_dht22_alwayson      # DHT22, always on (default)
pio run -e lolin32_sht31_alwayson      # SHT31, always on
pio run -e lolin32_dht22_deepsleep     # DHT22, battery
pio run -e lolin32_sht31_deepsleep     # SHT31, battery
```

## Test

```bash
pio test -e native
python test/run_native.py
```

Tests run on your PC. No device needed.

## Good to know

- HTTP is off by default. HTTPS needs the server root CA in your secrets.
- API keys are never printed to serial.
- Queue holds 256 readings (~42 min at 10 s interval). Full queue drops
  new readings — it never overwrites unsent ones.
- A reading is deleted only after a valid server ACK
  (`accepted: true`). Bad replies keep the reading queued.
- OTA is off by default. Enable it in secrets, trigger by serial
  `OTA <sha256>`.
