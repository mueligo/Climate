# Reliable DHT22 Temperature Logger Implementation Plan

## Scope and constraints

- Keep the existing WEMOS LOLIN32, DHT22, GPIO 15 wiring, PlatformIO, and Wokwi simulation.
- The DHT22 limits absolute measurement accuracy; software cannot make it a laboratory-grade sensor.
- The goal is a robust local logger: validated acquisition, deterministic filtering, debounced alarms, configuration validation, diagnostics, and machine-readable telemetry.
- No cloud, SD card, or Wi-Fi credentials are added because none are available in the current hardware/configuration.

## Research-based decisions

- Wokwi recommends DHT sensor library for ESPx for ESP32 DHT22 use; continue using DHTesp with an explicit DHT22 model.
- DHTesp documents a 2-second minimum sampling period for DHT22. The 10-second cadence exceeds that limit.
- Use median-of-three and an exponential moving average (EMA) to reduce transient noise while retaining the raw reading for auditability.
- Use hysteresis plus consecutive-sample debounce to prevent alarm flapping around a threshold.
- Use a bounded in-memory sample history rather than frequent flash writes. Espressif documents that NVS is intended for small, relatively stable configuration rather than continually growing telemetry logs.
- Retain CSV serial output as the durable interface available in current hardware; include schema/version and diagnostic counters.

## File Structure

- `src/config/logger_config.h` — validated operating policy: sensor range, thresholds, hysteresis, filtering, debounce, and cadence.
- `src/sensors/temperature_logger.h` — portable domain model and APIs for validation, filtering, alarm transition, and rolling summary.
- `src/sensors/temperature_logger.cpp` — pure logic with no Arduino dependency.
- `src/sensors/sensor_adapter.*` — dual-mode sensor adapter (DHT22 on 1-wire, SHT31 on I2C) with bounded read retries.
- `src/app/main.cpp` — orchestration, health counters, boot diagnostics, serial schema, and cadence.
- `test/test_temperature_logger/test_main.cpp` — host-oriented tests for pure logic.

## Tasks

- [ ] Add tests for invalid input, median selection, EMA, hysteresis, debounce, and rolling summary.
- [ ] Add pure filtering, validation, and alarm-state logic.
- [ ] Add logger policy constants and validate them during boot.
- [ ] Integrate filtering and alarm transition into the DHT22 acquisition flow.
- [ ] Emit versioned CSV telemetry with raw/filtered values, quality flags, alarm state, and health counters.
- [ ] Build the LOLIN32 firmware and run the available host test command.
- [ ] Verify valid DHT22 data and high/low transitions in Wokwi.

## Verification

- `pio run`
- `pio test -e native` (requires a host C/C++ compiler; current environment has no `gcc`/`g++`)
- Wokwi: test normal, low, high, invalid/retry states and ensure alarms require consecutive valid samples.
