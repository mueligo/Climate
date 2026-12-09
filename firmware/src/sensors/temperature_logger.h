#pragma once

#include <stdint.h>

enum class TemperatureStatus : uint8_t
{
    kInvalid,
    kLow,
    kNormal,
    kHigh,
};

struct TemperatureSample
{
    float temperatureC;
    float humidityPercent;
    TemperatureStatus status;
    uint8_t attempts;
    bool valid;
};

struct FilteredMeasurement
{
    float rawTemperatureC;
    float rawHumidityPercent;
    float temperatureC;
    float humidityPercent;
    TemperatureStatus observedStatus;
    TemperatureStatus status;
    bool valid;
    bool filtered;
};

TemperatureStatus classifyTemperature(float temperatureC, float lowThresholdC,
                                      float highThresholdC);
bool isMeasurementPlausible(float temperatureC, float humidityPercent);
float medianOfThree(float first, float second, float third);
float exponentialMovingAverage(float previous, float measurement, float alpha);
TemperatureStatus classifyTemperatureWithHysteresis(float temperatureC,
                                                    TemperatureStatus currentStatus,
                                                    float lowThresholdC,
                                                    float highThresholdC,
                                                    float hysteresisC);
const char *temperatureStatusToString(TemperatureStatus status);

class AlarmDebouncer
{
public:
    explicit AlarmDebouncer(uint8_t requiredConsecutiveSamples,
                            TemperatureStatus initialStatus = TemperatureStatus::kNormal);

    TemperatureStatus update(TemperatureStatus observedStatus);
    TemperatureStatus current() const;

private:
    uint8_t requiredConsecutiveSamples_;
    uint8_t consecutiveSamples_;
    TemperatureStatus currentStatus_;
    TemperatureStatus candidateStatus_;
};

class MeasurementFilter
{
public:
    explicit MeasurementFilter(float emaAlpha);

    FilteredMeasurement update(const TemperatureSample &sample, float lowThresholdC,
                               float highThresholdC, float hysteresisC,
                               AlarmDebouncer &debouncer);

    // Restore EMA state from RTC memory (deep-sleep mode).
    // Call before the first update() after a warm wake.
    void restoreEma(float temperatureC, float humidityPercent);

    float emaTemperature() const  { return emaTemperatureC_; }
    float emaHumidity()    const  { return emaHumidityPercent_; }

private:
    float emaAlpha_;
    float temperatures_[3];
    float humidities_[3];
    uint8_t sampleCount_;
    uint8_t nextIndex_;
    bool hasEma_;
    float emaTemperatureC_;
    float emaHumidityPercent_;
};
