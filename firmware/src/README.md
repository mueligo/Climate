# Source layout

```text
src/
  app/        entry points (always-on, deep-sleep)
  config/     defaults + secrets template
  platform/   ESP32 runtime, OTA, deep sleep, serial commands
  sensors/    DHT22/SHT31 + filtering
  storage/    offline queue (LittleFS) + CRC
  telemetry/  HTTP client + server protocol
```

One folder, one job. Build target decides sensor and power mode:

- `lolin32_dht22_alwayson` · `lolin32_sht31_alwayson`
- `lolin32_dht22_deepsleep` · `lolin32_sht31_deepsleep`
