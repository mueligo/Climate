#pragma once

#include <stdint.h>

#include "temperature_logger.h"

#if defined(CLIMATE_SENSOR_SHT31)
#include <Adafruit_SHT31.h>
#else
#include <DHTesp.h>
#endif

// Dual-mode sensor adapter: DHT22 on 1-wire by default, SHT31 on I2C
// when CLIMATE_SENSOR_SHT31 is defined. The same class name is used
// across both entry points (app/main.cpp and app/main_deep_sleep.cpp).
class SensorAdapter
{
public:
    explicit SensorAdapter(uint8_t pin);

    void begin();
    TemperatureSample read(uint8_t maxAttempts, uint32_t retryDelayMs,
                           float lowThresholdC, float highThresholdC);

private:
    uint8_t pin_;
    bool ready_;
#if defined(CLIMATE_SENSOR_SHT31)
    Adafruit_SHT31 sensor_;
#else
    DHTesp sensor_;
#endif
};
