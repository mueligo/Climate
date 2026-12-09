#pragma once

#include "runtime.h"
#include "temperature_logger.h"

class TelemetryPublisher
{
public:
    bool publish(const FilteredMeasurement &measurement, uint32_t sequence,
                 uint64_t sampledUptimeMs, time_t sampledAt);

    // Deep-sleep mode: upload all pending queue entries synchronously.
    // Returns when queue is drained or timeoutMs elapses.
    void flushSync(uint32_t timeoutMs);

    // Deep-sleep mode: persist the last publish() payload to LittleFS
    // without attempting network upload (used when WiFi is unavailable).
    void persistOnly();
};
