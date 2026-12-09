# Server protocol

Firmware only. Implement these 3 endpoints on your server.

Base URL must end with `/api/v1/telemetry`. All requests:
`Authorization: Bearer <API_KEY>`, `Content-Type: application/json`.
No redirects. Response needs `Content-Length` (max 4096 bytes).

## 1. POST telemetry

`POST /api/v1/telemetry`

```json
{
  "deviceId": "my-sensor-001",
  "bootId": "aabbccdd-0001-...",
  "sequence": 42,
  "temperatureC": 24.5,
  "humidityPercent": 51.25,
  "rawTemperatureC": 24.0,
  "rawHumidityPercent": 50.25,
  "status": "OK",
  "sampledUptimeMs": 10000,
  "sampledAt": "2026-09-18T00:00:00Z",
  "timeQuality": "synced",
  "diagnostics": {},
  "delivery": { "bootId": "...", "uptimeMs": 123456 }
}
```

| Field | Notes |
|---|---|
| `deviceId`, `bootId`, `sequence` | Dedup key: `(deviceId, bootId, sequence)` |
| `temperatureC`, `humidityPercent` | Calibrated, filtered values |
| `rawTemperatureC`, `rawHumidityPercent` | Before calibration |
| `status` | `OK` / `LOW` / `HIGH` (temperature) |
| `sampledUptimeMs` | Always present |
| `sampledAt` | Only when device clock is synced (ISO 8601 UTC) |
| `timeQuality` | `synced`, or `received` if unsynced — treat as history, not live |
| `delivery` | Send-time context. Ignore for storage/dedup |

Reply ACK — **save first, then ACK**:

```json
{ "accepted": true, "duplicate": false, "id": 1234 }
```

Replay of same sample → `duplicate: true`. Same key, different payload → `409`.

| Your reply | Firmware does |
|---|---|
| 2xx + valid ACK | Deletes the reading |
| 400/401/403/409 | Keeps reading, retries in 5–6 min |
| 5xx / timeout / bad body | Keeps reading, backoff 2 s → 320 s |

## 2. GET device config

`GET /api/v1/device/config?deviceId=...` (every 60 s)

```json
{
  "config": {
    "version": 3,
    "sampleIntervalMs": 10000,
    "temperatureLow": 18.0,
    "temperatureHigh": 30.0,
    "humidityLow": 30.0,
    "humidityHigh": 70.0,
    "humidityAlertsEnabled": false,
    "temperatureOffset": 0.0,
    "humidityOffset": 0.0,
    "emaAlpha": 0.35,
    "hysteresisC": 1.0,
    "debounceSamples": 2
  }
}
```

Applied only if: all fields correct type, `version` newer than current,
and values in bounds — interval 2000–3600000 ms, temp −40…80 (low<high),
humidity 0…100 (low<high), offsets −10…10 / −20…20, alpha 0.05…1,
hysteresis 0…10 and < temp span, debounce 1…10. Else last valid config stays.

## 3. POST heartbeat

Every 15 s, even when sensor fails:

```json
{ "deviceId": "my-sensor-001", "diagnostics": {} }
```

Any 2xx is fine. Body ignored.

## Diagnostics fields

`uptimeMs` · `rssi` · `freeHeap` · `queueDepth`/`queueCapacity` (256) ·
`droppedReadings` · `sensorFailures` · `storageFailures` · `corruptRecords` ·
`storageReady` · `firmwareVersion` · `configVersion` · `sampleIntervalMs` ·
`clockSynced` · `resetReason` · `rollbackAvailable` · `otaState`

## Server checklist

1. Per-device Bearer auth. Unknown key → `401`.
2. Save telemetry transactionally **before** ACK.
3. Dedup on `(deviceId, bootId, sequence)`.
4. ACK exactly `{"accepted":true,"duplicate":<bool>,"id":<positive int>}`.
5. Serve HTTPS. Give device the **root** CA (`ROOT_CA` in secrets).
