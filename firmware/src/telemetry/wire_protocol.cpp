#include "wire_protocol.h"
#include <stdio.h>
#include <string.h>

namespace {
bool jsonWhitespace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool oneCompleteObject(const char *input, size_t length) {
  if (!input) return false;
  size_t i = 0;
  while (i < length && jsonWhitespace(input[i])) ++i;
  if (i == length || input[i] != '{') return false;
  unsigned depth = 0;
  bool quoted = false, escaped = false;
  for (; i < length; ++i) {
    const char c = input[i];
    if (c == '\0') return false;
    if (quoted) {
      if (escaped) escaped = false;
      else if (c == '\\') escaped = true;
      else if (c == '"') quoted = false;
    } else if (c == '"') quoted = true;
    else if (c == '{') ++depth;
    else if (c == '}' && --depth == 0) {
      for (++i; i < length; ++i) if (!jsonWhitespace(input[i])) return false;
      return true;
    }
  }
  return false;
}
}

bool serializeReading(const WireReading &r, JsonObjectConst diagnostics, char *output, size_t capacity) {
  StaticJsonDocument<2048> doc;
  doc["deviceId"] = r.deviceId; doc["bootId"] = r.bootId; doc["sequence"] = r.sequence;
  doc["temperatureC"] = r.temperatureC; doc["humidityPercent"] = r.humidityPercent;
  doc["rawTemperatureC"] = r.rawTemperatureC; doc["rawHumidityPercent"] = r.rawHumidityPercent;
  doc["status"] = r.status; doc["sampledUptimeMs"] = r.sampledUptimeMs;
  if (r.sampledAt) { doc["sampledAt"] = r.sampledAt; doc["timeQuality"] = "synced"; }
  else doc["timeQuality"] = "received";
  doc["diagnostics"] = diagnostics;
  if (doc.overflowed() || measureJson(doc) >= capacity) return false;
  return serializeJson(doc, output, capacity) > 0;
}

bool validAcknowledgement(const char *response, size_t length) {
  // ArduinoJson intentionally accepts a complete object prefix; require the
  // HTTP body to contain exactly one object, with only JSON whitespace after it.
  if (!oneCompleteObject(response, length)) return false;
  StaticJsonDocument<256> doc;
  return !deserializeJson(doc, response, length) && doc["accepted"].is<bool>() && doc["accepted"].as<bool>() &&
    doc["duplicate"].is<bool>() && doc["id"].is<uint64_t>() && doc["id"].as<uint64_t>() > 0;
}
bool parseDeviceConfig(JsonVariantConst source, reliability::DeviceConfig &c) {
  if (!source.is<JsonObjectConst>()) return false;
  if (!source["version"].is<uint32_t>() || !source["sampleIntervalMs"].is<uint32_t>() ||
      !source["debounceSamples"].is<unsigned int>() || !source["humidityAlertsEnabled"].is<bool>()) return false;
  const char *fields[] = {"temperatureLow", "temperatureHigh", "humidityLow", "humidityHigh", "temperatureOffset", "humidityOffset", "emaAlpha", "hysteresisC"};
  for (const char *field : fields) if (!source[field].is<float>()) return false;
  if (source["debounceSamples"].as<unsigned int>() > 10) return false;
  c.version = source["version"]; c.sampleIntervalMs = source["sampleIntervalMs"];
  c.temperatureLow = source["temperatureLow"]; c.temperatureHigh = source["temperatureHigh"];
  c.humidityLow = source["humidityLow"]; c.humidityHigh = source["humidityHigh"];
  c.humidityAlertsEnabled = source["humidityAlertsEnabled"];
  c.temperatureOffset = source["temperatureOffset"]; c.humidityOffset = source["humidityOffset"];
  c.emaAlpha = source["emaAlpha"]; c.hysteresisC = source["hysteresisC"]; c.debounceSamples = source["debounceSamples"];
  return reliability::validConfig(c);
}
bool addDeliveryContext(const char *payload, const char *boot, uint64_t uptime, char *output, size_t capacity) {
  if (!payload || !reliability::validDeviceId(boot)) return false;
  size_t length = strlen(payload);
  if (!length || payload[0] != '{' || payload[length - 1] != '}' || length + 1 >= capacity) return false;
  memcpy(output, payload, length - 1);
  const int added = snprintf(output + length - 1, capacity - length + 1,
    "%s\"delivery\":{\"bootId\":\"%s\",\"uptimeMs\":%llu}}", length > 2 ? "," : "", boot, static_cast<unsigned long long>(uptime));
  return added > 0 && static_cast<size_t>(added) < capacity - length + 1;
}
