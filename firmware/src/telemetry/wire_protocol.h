#pragma once
#include <ArduinoJson.h>
#include "reliability.h"
bool validAcknowledgement(const char *response, size_t length);
bool parseDeviceConfig(JsonVariantConst source, reliability::DeviceConfig &config);
bool addDeliveryContext(const char *immutablePayload, const char *bootId, uint64_t uptime,
                        char *output, size_t capacity);
struct WireReading {
  const char *deviceId, *bootId;
  uint32_t sequence;
  float temperatureC, humidityPercent, rawTemperatureC, rawHumidityPercent;
  const char *status;
  uint64_t sampledUptimeMs;
  const char *sampledAt; // nullptr means explicitly unsynced
};
bool serializeReading(const WireReading &reading, JsonObjectConst diagnostics, char *output, size_t capacity);
