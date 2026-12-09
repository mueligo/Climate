#pragma once

#include <stdint.h>

// Compile-time defaults. Override any of these from platformio.local.ini:
//   build_flags = -DCLIMATE_DHT_PIN=4
// Keep these compile-time for stable embedded builds and predictable binaries.
#ifndef CLIMATE_DHT_PIN
#define CLIMATE_DHT_PIN 15
#endif
#ifndef CLIMATE_I2C_SDA_PIN
#define CLIMATE_I2C_SDA_PIN 21
#endif
#ifndef CLIMATE_I2C_SCL_PIN
#define CLIMATE_I2C_SCL_PIN 22
#endif
#ifndef CLIMATE_SHT31_ADDRESS
#define CLIMATE_SHT31_ADDRESS 0x44
#endif
#ifndef CLIMATE_SENSOR_WARMUP_MS
#define CLIMATE_SENSOR_WARMUP_MS 2500UL
#endif
#ifndef CLIMATE_LOG_INTERVAL_MS
#define CLIMATE_LOG_INTERVAL_MS 10000UL
#endif
#ifndef CLIMATE_MAX_READ_ATTEMPTS
#define CLIMATE_MAX_READ_ATTEMPTS 3
#endif
#ifndef CLIMATE_RETRY_DELAY_MS
#define CLIMATE_RETRY_DELAY_MS 2000UL
#endif
#ifndef CLIMATE_EMA_ALPHA
#define CLIMATE_EMA_ALPHA 0.35F
#endif
#ifndef CLIMATE_ALARM_HYSTERESIS_C
#define CLIMATE_ALARM_HYSTERESIS_C 1.0F
#endif
#ifndef CLIMATE_ALARM_DEBOUNCE_SAMPLES
#define CLIMATE_ALARM_DEBOUNCE_SAMPLES 2
#endif
#ifndef CLIMATE_LOW_TEMPERATURE_C
#define CLIMATE_LOW_TEMPERATURE_C 18.0F
#endif
#ifndef CLIMATE_HIGH_TEMPERATURE_C
#define CLIMATE_HIGH_TEMPERATURE_C 30.0F
#endif

namespace logger_config
{

    constexpr uint8_t kDhtPin = CLIMATE_DHT_PIN;
    constexpr uint8_t kI2cSdaPin = CLIMATE_I2C_SDA_PIN;
    constexpr uint8_t kI2cSclPin = CLIMATE_I2C_SCL_PIN;
    constexpr uint8_t kSht31Address = CLIMATE_SHT31_ADDRESS;
    constexpr uint32_t kSensorWarmupMs = CLIMATE_SENSOR_WARMUP_MS;
    constexpr uint32_t kLogIntervalMs = CLIMATE_LOG_INTERVAL_MS;
    constexpr uint8_t kMaxReadAttempts = CLIMATE_MAX_READ_ATTEMPTS;
    constexpr uint32_t kRetryDelayMs = CLIMATE_RETRY_DELAY_MS;
    constexpr float kEmaAlpha = CLIMATE_EMA_ALPHA;
    constexpr float kAlarmHysteresisC = CLIMATE_ALARM_HYSTERESIS_C;
    constexpr uint8_t kAlarmDebounceSamples = CLIMATE_ALARM_DEBOUNCE_SAMPLES;
    constexpr float kLowTemperatureC = CLIMATE_LOW_TEMPERATURE_C;
    constexpr float kHighTemperatureC = CLIMATE_HIGH_TEMPERATURE_C;

    static_assert(kDhtPin <= 39, "DHT pin must be a valid ESP32 GPIO number");
    static_assert(kI2cSdaPin <= 39, "I2C SDA pin must be a valid ESP32 GPIO number");
    static_assert(kI2cSclPin <= 39, "I2C SCL pin must be a valid ESP32 GPIO number");
    static_assert(kSht31Address == 0x44 || kSht31Address == 0x45, "SHT31 address must be 0x44 or 0x45");
    static_assert(kSensorWarmupMs >= 1000, "Sensor warmup should be at least 1000 ms");
    static_assert(kLogIntervalMs >= 2000, "DHT22 requires at least 2000 ms between reads");
    static_assert(kMaxReadAttempts >= 1 && kMaxReadAttempts <= 10, "Read attempts must be 1..10");
    static_assert(kRetryDelayMs >= 2000, "DHT22 retry delay must be at least 2000 ms");
    static_assert(kEmaAlpha >= 0.05F && kEmaAlpha <= 1.0F, "EMA alpha must be 0.05..1.0");
    static_assert(kAlarmDebounceSamples >= 1 && kAlarmDebounceSamples <= 10, "Debounce samples must be 1..10");
    static_assert(kLowTemperatureC < kHighTemperatureC, "Low temperature threshold must be below high threshold");
    
} // namespace logger_config
