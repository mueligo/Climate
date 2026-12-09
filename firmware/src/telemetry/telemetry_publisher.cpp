#include "telemetry_publisher.h"
#include "wire_protocol.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <WiFi.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <time.h>
#include <string.h>

namespace {
// Sixteen small segment files bound LittleFS CTZ copy-on-write amplification.
// Each contains 16 fixed slots; rewriting a slot copies at most ~25 KiB.
class FlashStorage : public reliability::Storage {
  void path(size_t slot, char *name, size_t length) { snprintf(name, length, "/queue%02u.bin", unsigned(slot / 16)); }
public:
  bool readRecord(size_t slot, reliability::Record &r) override {
    char name[24]; path(slot, name, sizeof(name));
    const size_t offset = (slot % 16) * sizeof(r);
    memset(&r, 0, sizeof(r));
    if (!LittleFS.exists(name)) return false;
    File file = LittleFS.open(name, "r");
    if (!file) return true; // existing unreadable file is corruption
    if (file.size() <= offset) return false;
    if (!file.seek(offset)) return true;
    const size_t count = file.read(reinterpret_cast<uint8_t *>(&r), sizeof(r));
    // Partial tails become corrupt records; all-zero holes are unwritten slots.
    bool nonzero = false;
    const auto *bytes = reinterpret_cast<const uint8_t *>(&r);
    for (size_t i = 0; i < count; ++i) nonzero |= bytes[i] != 0;
    return nonzero || count != sizeof(r);
  }
  bool writeRecord(size_t slot, const reliability::Record &r) override {
    char name[24]; path(slot, name, sizeof(name));
    File file = LittleFS.open(name, LittleFS.exists(name) ? "r+" : "w+");
    if (!file) return false;
    const size_t offset = (slot % 16) * sizeof(r);
    uint8_t zeros[128] = {};
    if (file.size() < offset) {
      if (!file.seek(file.size())) return false;
      while (file.position() < offset) {
        const size_t length = min(sizeof(zeros), offset - file.position());
        if (file.write(zeros, length) != length) return false;
      }
    }
    if (!file.seek(offset) || file.write(reinterpret_cast<const uint8_t *>(&r), sizeof(r)) != sizeof(r)) return false;
    file.flush(); file.close(); return true;
  }
  bool readCheckpoint(size_t slot, reliability::Checkpoint &c) override {
    const char *name = slot ? "/ack1.bin" : "/ack0.bin";
    if (!LittleFS.exists(name)) return false;
    File file = LittleFS.open(name, "r");
    if (!file) return false;
    memset(&c, 0, sizeof(c)); file.read(reinterpret_cast<uint8_t *>(&c), sizeof(c)); return true;
  }
  bool writeCheckpoint(size_t slot, const reliability::Checkpoint &c) override {
    File file = LittleFS.open(slot ? "/ack1.bin" : "/ack0.bin", "w");
    if (!file || file.write(reinterpret_cast<const uint8_t *>(&c), sizeof(c)) != sizeof(c)) return false;
    file.flush(); file.close(); return true;
  }
};

bool request(const char *method, const String &url, const String &body, String &response, int &code) {
  code = -1; response = "";
  if (WiFi.status() != WL_CONNECTED || !reliability::validUrl(url.c_str(), settings.allowHttp)) return false;
  const bool secure = url.startsWith("https://");
  if (secure && (!clockSynced() || !settings.ca || !settings.ca[0])) return false;
  WiFiClient plain; WiFiClientSecure tls;
  if (secure) { tls.setCACert(settings.ca); tls.setHandshakeTimeout(8); }
  HTTPClient http;
  http.setConnectTimeout(5000); http.setTimeout(5000);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(secure ? static_cast<WiFiClient &>(tls) : plain, url)) return false;
  http.addHeader("Authorization", "Bearer " + settings.apiKey);
  http.addHeader("Content-Type", "application/json");
  code = strcmp(method, "GET") == 0 ? http.GET() : http.POST(body);
  // Bounded response and total body deadline. API JSON has Content-Length;
  // unexpected chunked/oversized responses never acknowledge a queued sample.
  const int length = http.getSize();
  if (length > 0 && length <= 4096) {
    response.reserve(length);
    WiFiClient *stream = http.getStreamPtr();
    const uint64_t deadline = uptimeMs() + 5000;
    while (response.length() < static_cast<size_t>(length) && uptimeMs() < deadline) {
      while (stream->available() && response.length() < static_cast<size_t>(length)) response += static_cast<char>(stream->read());
      esp_task_wdt_reset(); delay(1);
    }
    if (response.length() != static_cast<size_t>(length)) response = "";
  }
  http.end(); esp_task_wdt_reset(); return code >= 200 && code < 300;
}
String apiRoot() { return settings.apiUrl.substring(0, settings.apiUrl.length() - strlen("/telemetry")); }
} // namespace

bool TelemetryPublisher::publish(const FilteredMeasurement &m, uint32_t sequence, uint64_t sampledUptimeMs, time_t sampledAt) {
  char iso[25] = {};
  if (sampledAt >= 1704067200) {
    struct tm utc; gmtime_r(&sampledAt, &utc); strftime(iso, sizeof(iso), "%Y-%m-%dT%H:%M:%SZ", &utc);
  }
  StaticJsonDocument<1024> diagnostics;
  addDiagnostics(diagnostics.to<JsonObject>(), stateSnapshot());
  const WireReading reading{settings.deviceId.c_str(), bootId, sequence, m.temperatureC, m.humidityPercent,
    m.rawTemperatureC, m.rawHumidityPercent,
    m.status == TemperatureStatus::kHigh ? "HIGH" : m.status == TemperatureStatus::kLow ? "LOW" : "OK",
    sampledUptimeMs, iso[0] ? iso : nullptr};
  Payload payload{};
  const bool valid = !diagnostics.overflowed() && serializeReading(reading, diagnostics.as<JsonObjectConst>(), payload.text, sizeof(payload.text));
  if (!valid || xQueueSend(incomingSamples, &payload, 0) != pdTRUE) {
    xSemaphoreTake(stateMutex, portMAX_DELAY); ++runtime.dropped; xSemaphoreGive(stateMutex); return false;
  }
  return true;
}

void storageTask(void *) {
  esp_task_wdt_add(nullptr);
  FlashStorage storage; reliability::DurableQueue queue(storage);
  bool mounted = LittleFS.begin(false);
  if (mounted) mounted = queue.recover();
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  runtime.storageReady = mounted; runtime.storageMounted = mounted; runtime.storageStarted = true;
  if (!mounted) ++runtime.storageFailures;
  xSemaphoreGive(stateMutex);
  bool outstanding = false;
  uint64_t lastCheckpoint = uptimeMs();
  uint32_t previousDrop = 0, previousFailure = 0, previousCorrupt = 0;
  for (;;) {
    esp_task_wdt_reset();
    bool initialize = false;
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    initialize = runtime.initializeStorage; runtime.initializeStorage = false;
    xSemaphoreGive(stateMutex);
    if (initialize && !mounted) {
      LittleFS.end();
      mounted = LittleFS.format() && LittleFS.begin(false) && queue.recover();
      Serial.println(mounted ? "Storage initialized." : "Storage initialization failed.");
    }
    reliability::DeviceConfig config;
    if (xQueueReceive(configUpdates, &config, 0) == pdTRUE) {
      if (saveConfig(config)) {
        xSemaphoreTake(stateMutex, portMAX_DELAY); runtime.desiredConfig = config; xSemaphoreGive(stateMutex);
      } else { xSemaphoreTake(stateMutex, portMAX_DELAY); ++runtime.storageFailures; xSemaphoreGive(stateMutex); }
    }
    uint64_t ack;
    if (xQueueReceive(acknowledgedRecords, &ack, 0) == pdTRUE && mounted) { queue.acknowledge(ack); outstanding = false; }
    Payload payload{};
    if (xQueueReceive(incomingSamples, &payload, pdMS_TO_TICKS(20)) == pdTRUE) {
      if (mounted) queue.append(payload.text, strlen(payload.text));
      else { xSemaphoreTake(stateMutex, portMAX_DELAY); ++runtime.dropped; xSemaphoreGive(stateMutex); }
    }
    if (mounted && !outstanding) {
      reliability::Record record{};
      if (queue.peek(record) && xQueueSend(outgoingRecords, &record, 0) == pdTRUE) outstanding = true;
    }
    if (mounted && uptimeMs() - lastCheckpoint >= 60000) { queue.checkpoint(); lastCheckpoint = uptimeMs(); }
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    runtime.storageReady = mounted && queue.writable(); runtime.storageMounted = mounted; runtime.queueDepth = queue.depth();
    runtime.dropped += queue.dropped - previousDrop; runtime.storageFailures += queue.writeFailures - previousFailure; runtime.corrupt += queue.corrupt - previousCorrupt;
    previousDrop = queue.dropped; previousFailure = queue.writeFailures; previousCorrupt = queue.corrupt;
    runtime.storageProgressMs = uptimeMs();
    xSemaphoreGive(stateMutex);
  }
}

// ── Deep-sleep synchronous helpers ───────────────────────────────────────────
// These bypass the FreeRTOS task pipeline and drive queue→LittleFS→HTTP inline.
// They are only called from main_deep_sleep.cpp; the always-on path never uses them.

void TelemetryPublisher::persistOnly() {
  FlashStorage storage;
  reliability::DurableQueue queue(storage);
  if (!LittleFS.begin(false)) return;
  if (!queue.recover()) return;
  Payload payload{};
  while (xQueueReceive(incomingSamples, &payload, 0) == pdTRUE) {
    queue.append(payload.text, strlen(payload.text));
    // Flush outgoing so network can pick it up next wake.
    reliability::Record rec{};
    if (queue.peek(rec))
      xQueueSend(outgoingRecords, &payload, 0);
  }
  queue.checkpoint();
}

void TelemetryPublisher::flushSync(const uint32_t timeoutMs) {
  // 1. Drain incomingSamples → LittleFS queue.
  FlashStorage storage;
  reliability::DurableQueue queue(storage);
  if (!LittleFS.begin(false) || !queue.recover()) {
    Serial.println("[flushSync] storage unavailable");
    return;
  }
  Payload inPayload{};
  while (xQueueReceive(incomingSamples, &inPayload, 0) == pdTRUE)
    queue.append(inPayload.text, strlen(inPayload.text));
  queue.checkpoint();

  // 2. Upload pending records.
  const uint64_t deadline = uptimeMs() + timeoutMs;
  reliability::Record rec{};
  while (uptimeMs() < deadline) {
    esp_task_wdt_reset();
    if (!queue.peek(rec)) break; // queue empty — done
    char body[reliability::kPayloadSize + 160];
    if (!addDeliveryContext(rec.payload, bootId, uptimeMs(), body, sizeof(body))) break;
    String response; int code = -1;
    if (request("POST", settings.apiUrl, body, response, code)
        && validAcknowledgement(response.c_str(), response.length())) {
      queue.acknowledge(rec.ordinal);
      queue.checkpoint();
    } else {
      Serial.printf("[flushSync] upload failed code=%d — will retry next wake\n", code);
      break; // leave in queue, sleep and retry
    }
  }
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  runtime.queueDepth = static_cast<uint32_t>(queue.depth());
  xSemaphoreGive(stateMutex);
}

void networkTask(void *) {
  esp_task_wdt_add(nullptr);
  WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true);
  startClockSync();
  xSemaphoreTake(stateMutex, portMAX_DELAY); runtime.networkStarted = true; xSemaphoreGive(stateMutex);
  reliability::Record record{}; bool pending = false;
  uint64_t nextConnect = 0, nextSend = 0, nextConfig = 0, nextHeartbeat = 0;
  uint8_t failures = 0;
  // Guard against an infinite WiFi-reconnect loop: reboot after ~15 min offline.
  // ESPHome uses a 900000 ms default reboot_timeout; keep Climate aligned
  // with that proven behavior instead of rebooting on short AP outages.
  // Each WiFi.begin() attempt is spaced 30 s apart, so 30 misses ≈ 900 s.
  uint8_t wifiMisses = 0;
  static constexpr uint8_t kWifiRebootMisses = 30;
  const bool configured = settings.credentialsValid && settings.ssid.length() && settings.apiKey.length() && settings.apiUrl.endsWith("/api/v1/telemetry") &&
    reliability::validUrl(settings.apiUrl.c_str(), settings.allowHttp) && reliability::validDeviceId(settings.deviceId.c_str());
  if (!configured) Serial.println("Network configuration unavailable or invalid; samples remain queued.");
  for (;;) {
    esp_task_wdt_reset();
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    runtime.networkProgressMs = uptimeMs();
    const bool probation = runtime.bootProbation;
    xSemaphoreGive(stateMutex);
    // Pending OTA images prove local task liveness before starting remote I/O.
    // Offline operation and slow TLS must not influence boot confirmation.
    if (probation) { delay(50); continue; }
    uint64_t now = uptimeMs();
    if (configured && WiFi.status() != WL_CONNECTED && now >= nextConnect) {
      if (wifiMisses >= kWifiRebootMisses) {
        Serial.println("WiFi stuck — rebooting to recover.");
        esp_restart();
      }
      WiFi.begin(settings.ssid.c_str(), settings.password.c_str());
      nextConnect = now + 30000;
      ++wifiMisses;
    }
    if (configured && WiFi.status() == WL_CONNECTED) {
      if (wifiMisses > 0) { wifiMisses = 0; failures = 0; nextSend = 0; } // fresh connection — reset backoff
      wifiMisses = 0;
    }
    if (!pending) pending = xQueueReceive(outgoingRecords, &record, 0) == pdTRUE;
    if (configured && WiFi.status() == WL_CONNECTED) {
      String response; int code = -1;
      if (pending && now >= nextSend && stateSnapshot().identityReady) {
        // Only this request receives transient delivery context. Persisted JSON
        // and its diagnostics retain the original sample fingerprint.
        char body[reliability::kPayloadSize + 160];
        const bool contextValid = addDeliveryContext(record.payload, bootId, uptimeMs(), body, sizeof(body));
        if (contextValid && request("POST", settings.apiUrl, body, response, code) && validAcknowledgement(response.c_str(), response.length())) {
          if (xQueueSend(acknowledgedRecords, &record.ordinal, pdMS_TO_TICKS(100)) == pdTRUE) { pending = false; failures = 0; }
          nextSend = uptimeMs() + 100;
        } else {
          if (failures < 255) ++failures;
          const bool permanent = code >= 400 && code < 500 && code != 408 && code != 429;
          nextSend = uptimeMs() + reliability::retryDelay(failures, esp_random(), permanent);
          Serial.printf("Telemetry retained; HTTP %d, retry in %llu ms.\n", code, nextSend - uptimeMs());
        }
      }
      esp_task_wdt_reset(); now = uptimeMs();
      if (now >= nextConfig) {
        nextConfig = now + 60000;
        if (request("GET", apiRoot() + "/device/config?deviceId=" + settings.deviceId, "", response, code)) {
          StaticJsonDocument<1536> doc; reliability::DeviceConfig candidate;
          if (!deserializeJson(doc, response) && parseDeviceConfig(doc["config"], candidate) && candidate.version > stateSnapshot().desiredConfig.version)
            xQueueOverwrite(configUpdates, &candidate);
        }
      }
      esp_task_wdt_reset(); now = uptimeMs();
      if (now >= nextHeartbeat) {
        nextHeartbeat = now + 15000;
        StaticJsonDocument<1536> doc; doc["deviceId"] = settings.deviceId;
        addDiagnostics(doc.createNestedObject("diagnostics"), stateSnapshot());
        String body; serializeJson(doc, body); request("POST", apiRoot() + "/device/heartbeat", body, response, code);
      }
      char sha[65] = {};
      xSemaphoreTake(stateMutex, portMAX_DELAY);
      if (runtime.otaRequested) { memcpy(sha, runtime.otaSha, sizeof(sha)); runtime.otaRequested = false; }
      xSemaphoreGive(stateMutex);
      if (sha[0]) performOta(sha);
    }
    delay(50);
  }
}
