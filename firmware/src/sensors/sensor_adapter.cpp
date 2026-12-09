#include "sensor_adapter.h"

#include <Arduino.h>
#include <math.h>

#include "logger_config.h"

#if defined(CLIMATE_SENSOR_SHT31)
#include <Wire.h>
#endif

SensorAdapter::SensorAdapter(const uint8_t pin) : pin_(pin), ready_(false) {}

void SensorAdapter::begin()
{
#if defined(CLIMATE_SENSOR_SHT31)
    (void) pin_;
    Wire.begin(logger_config::kI2cSdaPin, logger_config::kI2cSclPin);
    ready_ = sensor_.begin(logger_config::kSht31Address);
    if (!ready_)
    {
        Serial.println("SHT31 not found; readings will stay invalid.");
    }
#else
    sensor_.setup(pin_, DHTesp::DHT22);
    ready_ = true;
#endif
}

TemperatureSample SensorAdapter::read(const uint8_t maxAttempts,
                                      const uint32_t retryDelayMs,
                                      const float lowThresholdC,
                                      const float highThresholdC)
{
    if (!ready_)
    {
        return {NAN, NAN, TemperatureStatus::kInvalid, 0, false};
    }

    for (uint8_t attempt = 1; attempt <= maxAttempts; ++attempt)
    {
#if defined(CLIMATE_SENSOR_SHT31)
        const float temperatureC = sensor_.readTemperature();
        const float humidity = sensor_.readHumidity();
        const bool ok = isMeasurementPlausible(temperatureC, humidity);
#else
        const TempAndHumidity reading = sensor_.getTempAndHumidity();
        const float humidity = reading.humidity;
        const float temperatureC = reading.temperature;
        const bool ok = sensor_.getStatus() == DHTesp::ERROR_NONE &&
                        isMeasurementPlausible(temperatureC, humidity);
#endif

        if (ok)
        {
            return {temperatureC,
                    humidity,
                    classifyTemperature(temperatureC, lowThresholdC, highThresholdC),
                    attempt,
                    true};
        }

        if (attempt < maxAttempts)
        {
            delay(retryDelayMs < 2000 ? 2000 : retryDelayMs);
        }
    }

    return {NAN, NAN, TemperatureStatus::kInvalid, maxAttempts, false};
}
