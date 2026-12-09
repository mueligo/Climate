#include "temperature_logger.h"

#include <math.h>

namespace
{
    float clamp(const float value, const float lower, const float upper)
    {
        return value < lower ? lower : (value > upper ? upper : value);
    }
}

TemperatureStatus classifyTemperature(const float temperatureC,
                                      const float lowThresholdC,
                                      const float highThresholdC)
{
    if (!isfinite(temperatureC))
    {
        return TemperatureStatus::kInvalid;
    }

    if (temperatureC < lowThresholdC)
    {
        return TemperatureStatus::kLow;
    }

    if (temperatureC > highThresholdC)
    {
        return TemperatureStatus::kHigh;
    }

    return TemperatureStatus::kNormal;
}

bool isMeasurementPlausible(const float temperatureC, const float humidityPercent)
{
    return isfinite(temperatureC) && isfinite(humidityPercent) &&
           temperatureC >= -40.0F && temperatureC <= 80.0F &&
           humidityPercent >= 0.0F && humidityPercent <= 100.0F;
}

float medianOfThree(float first, float second, float third)
{
    if (first > second)
    {
        const float temporary = first;
        first = second;
        second = temporary;
    }
    if (second > third)
    {
        const float temporary = second;
        second = third;
        third = temporary;
    }
    if (first > second)
    {
        const float temporary = first;
        first = second;
        second = temporary;
    }
    return second;
}

float exponentialMovingAverage(const float previous, const float measurement,
                               const float alpha)
{
    return previous + clamp(alpha, 0.0F, 1.0F) * (measurement - previous);
}

TemperatureStatus classifyTemperatureWithHysteresis(const float temperatureC,
                                                    const TemperatureStatus currentStatus,
                                                    const float lowThresholdC,
                                                    const float highThresholdC,
                                                    const float hysteresisC)
{
    if (!isfinite(temperatureC))
    {
        return TemperatureStatus::kInvalid;
    }

    const float hysteresis = hysteresisC < 0.0F ? 0.0F : hysteresisC;
    if (currentStatus == TemperatureStatus::kHigh &&
        temperatureC > highThresholdC - hysteresis)
    {
        return TemperatureStatus::kHigh;
    }

    if (currentStatus == TemperatureStatus::kLow &&
        temperatureC < lowThresholdC + hysteresis)
    {
        return TemperatureStatus::kLow;
    }

    return classifyTemperature(temperatureC, lowThresholdC, highThresholdC);
}

const char *temperatureStatusToString(const TemperatureStatus status)
{
    switch (status)
    {
    case TemperatureStatus::kLow:
        return "LOW";
    case TemperatureStatus::kNormal:
        return "NORMAL";
    case TemperatureStatus::kHigh:
        return "HIGH";
    case TemperatureStatus::kInvalid:
    default:
        return "INVALID";
    }
}

AlarmDebouncer::AlarmDebouncer(const uint8_t requiredConsecutiveSamples,
                               const TemperatureStatus initialStatus)
    : requiredConsecutiveSamples_(requiredConsecutiveSamples == 0 ? 1 : requiredConsecutiveSamples),
      consecutiveSamples_(0),
      currentStatus_(initialStatus),
      candidateStatus_(initialStatus)
{
}

TemperatureStatus AlarmDebouncer::update(const TemperatureStatus observedStatus)
{
    if (observedStatus == TemperatureStatus::kInvalid)
    {
        candidateStatus_ = currentStatus_;
        consecutiveSamples_ = 0;
        return currentStatus_;
    }

    if (observedStatus == currentStatus_)
    {
        candidateStatus_ = currentStatus_;
        consecutiveSamples_ = 0;
        return currentStatus_;
    }

    if (observedStatus != candidateStatus_)
    {
        candidateStatus_ = observedStatus;
        consecutiveSamples_ = 1;
    }
    else if (consecutiveSamples_ < requiredConsecutiveSamples_)
    {
        ++consecutiveSamples_;
    }

    if (consecutiveSamples_ >= requiredConsecutiveSamples_)
    {
        currentStatus_ = candidateStatus_;
        consecutiveSamples_ = 0;
    }

    return currentStatus_;
}

TemperatureStatus AlarmDebouncer::current() const
{
    return currentStatus_;
}

MeasurementFilter::MeasurementFilter(const float emaAlpha)
    : emaAlpha_(clamp(emaAlpha, 0.0F, 1.0F)),
      temperatures_{0.0F, 0.0F, 0.0F},
      humidities_{0.0F, 0.0F, 0.0F},
      sampleCount_(0),
      nextIndex_(0),
      hasEma_(false),
      emaTemperatureC_(0.0F),
      emaHumidityPercent_(0.0F)
{
}

FilteredMeasurement MeasurementFilter::update(const TemperatureSample &sample,
                                              const float lowThresholdC,
                                              const float highThresholdC,
                                              const float hysteresisC,
                                              AlarmDebouncer &debouncer)
{
    if (!sample.valid || !isMeasurementPlausible(sample.temperatureC, sample.humidityPercent))
    {
        debouncer.update(TemperatureStatus::kInvalid);
        // A gap invalidates the smoothing history, including the EMA seed.
        sampleCount_ = nextIndex_ = 0;
        hasEma_ = false;
        return {sample.temperatureC, sample.humidityPercent, NAN, NAN,
                TemperatureStatus::kInvalid, TemperatureStatus::kInvalid, false, false};
    }

    temperatures_[nextIndex_] = sample.temperatureC;
    humidities_[nextIndex_] = sample.humidityPercent;
    nextIndex_ = (nextIndex_ + 1U) % 3U;
    if (sampleCount_ < 3U)
    {
        ++sampleCount_;
    }

    float filteredTemperature = sample.temperatureC;
    float filteredHumidity = sample.humidityPercent;
    const bool hasMedian = sampleCount_ == 3U;
    if (hasMedian)
    {
        filteredTemperature = medianOfThree(temperatures_[0], temperatures_[1], temperatures_[2]);
        filteredHumidity = medianOfThree(humidities_[0], humidities_[1], humidities_[2]);
    }

    if (!hasEma_)
    {
        emaTemperatureC_ = filteredTemperature;
        emaHumidityPercent_ = filteredHumidity;
        hasEma_ = true;
    }
    else
    {
        emaTemperatureC_ = exponentialMovingAverage(emaTemperatureC_, filteredTemperature, emaAlpha_);
        emaHumidityPercent_ = exponentialMovingAverage(emaHumidityPercent_, filteredHumidity, emaAlpha_);
    }

    const TemperatureStatus observed = classifyTemperatureWithHysteresis(
        emaTemperatureC_, debouncer.current(), lowThresholdC, highThresholdC, hysteresisC);
    return {sample.temperatureC, sample.humidityPercent, emaTemperatureC_, emaHumidityPercent_,
            observed, debouncer.update(observed), true, hasMedian};
}

void MeasurementFilter::restoreEma(const float temperatureC, const float humidityPercent)
{
    if (isfinite(temperatureC) && isfinite(humidityPercent)) {
        emaTemperatureC_    = temperatureC;
        emaHumidityPercent_ = humidityPercent;
        hasEma_ = true;
    }
}
