#include "runtime.h"
#include <Preferences.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <esp_system.h>
#include <time.h>
#include <esp_sntp.h>
#include <atomic>
#include <string.h>

Settings settings;
RuntimeState runtime;
SemaphoreHandle_t stateMutex = nullptr;
char bootId[64] = {};
QueueHandle_t incomingSamples = nullptr, outgoingRecords = nullptr, acknowledgedRecords = nullptr, configUpdates = nullptr;
uint64_t uptimeMs() { return static_cast<uint64_t>(esp_timer_get_time()) / 1000; }
static std::atomic<bool> receivedSntpTime{false};
bool clockSynced() { return receivedSntpTime.load() && time(nullptr) >= 1704067200; }
void startClockSync() {
  sntp_set_time_sync_notification_cb([](struct timeval *) { receivedSntpTime.store(true); });
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
}
RuntimeState stateSnapshot() {
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  const RuntimeState copy = runtime;
  xSemaphoreGive(stateMutex);
  return copy;
}
void addDiagnostics(JsonObject o, const RuntimeState &s) {
  o["uptimeMs"] = uptimeMs(); o["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : -127;
  o["freeHeap"] = ESP.getFreeHeap(); o["queueDepth"] = s.queueDepth;
  o["droppedReadings"] = s.dropped; o["sensorFailures"] = s.sensorFailures;
  o["firmwareVersion"] = kFirmwareVersion; o["configVersion"] = s.appliedConfig.version;
  o["clockSynced"] = clockSynced(); o["resetReason"] = String(static_cast<int>(esp_reset_reason()));
  o["storageFailures"] = s.storageFailures; o["corruptRecords"] = s.corrupt;
  o["queueCapacity"] = reliability::kCapacity; o["sampleIntervalMs"] = s.appliedConfig.sampleIntervalMs;
  o["storageReady"] = s.storageReady; o["rollbackAvailable"] = s.rollbackAvailable;
  // The snapshot can be a temporary; force an owned JSON string.
  o["otaState"] = String(s.otaState);
}
struct ConfigBlob { reliability::DeviceConfig config; uint32_t crc; };
bool loadConfig(reliability::DeviceConfig &config) {
  Preferences nvs;
  if (!nvs.begin("tt-config", false)) return false;
  if (!nvs.isKey("valid")) { nvs.end(); return false; }
  ConfigBlob b{};
  const bool ok = nvs.getBytesLength("valid") == sizeof(b) && nvs.getBytes("valid", &b, sizeof(b)) == sizeof(b);
  nvs.end();
  if (!ok || b.crc != reliability::checksum(&b, offsetof(ConfigBlob, crc)) || !reliability::validConfig(b.config)) return false;
  config = b.config; return true;
}
bool saveConfig(const reliability::DeviceConfig &config) {
  if (!reliability::validConfig(config)) return false;
  ConfigBlob b{}; b.config = config; b.crc = reliability::checksum(&b, offsetof(ConfigBlob, crc));
  Preferences nvs;
  if (!nvs.begin("tt-config", false)) return false;
  const bool written = nvs.putBytes("valid", &b, sizeof(b)) == sizeof(b);
  ConfigBlob verify{};
  const bool ok = written && nvs.getBytes("valid", &verify, sizeof(verify)) == sizeof(verify) && memcmp(&b, &verify, sizeof(b)) == 0;
  nvs.end(); return ok;
}
