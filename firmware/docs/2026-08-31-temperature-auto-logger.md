# Temperature Auto Logger Implementation Plan

## Context

- The project targets a WEMOS LOLIN32 (ESP32) using PlatformIO and a DHT22 on GPIO 4.
- The initial system must be dependable in Wokwi and on a physical board without relying on cloud credentials or unprovisioned external storage.
- Version one will provide structured CSV telemetry over the serial interface every 10 seconds, validity checks, bounded retry behavior, alarm states, and non-blocking scheduling.

## File Structure

- `src/app/main.cpp` — device entry point, serial setup, scheduling, status reporting, and sample logging.
- `src/config/logger_config.h` — centralized GPIO, cadence, retry, and threshold constants.
- `src/sensors/temperature_logger.h` — logger model types and public API.
- `src/sensors/temperature_logger.cpp` — sensor initialization, validation, retry, and alarm classification.
- `test/test_temperature_logger/test_main.cpp` — host-independent unit tests for pure sample classification logic.

## Tasks

- [ ] Add a failing test for valid, invalid, low, normal, and high temperature classification.
- [ ] Implement pure classification logic and run the focused test.
- [ ] Add resilient DHT22 reading with a bounded retry policy.
- [ ] Add non-blocking 10-second scheduling and CSV serial output.
- [ ] Add boot/status messages and counters for observability.
- [ ] Build the LOLIN32 firmware and run the automated test suite.
- [ ] Start Wokwi and verify serial output and status behavior.

## Verification

- `pio test -e native`
- `pio run`
- In Wokwi, confirm a CSV header is emitted once and a sample is emitted every 10 seconds.
- Change the simulated DHT22 temperature to exercise low/normal/high alarms.
