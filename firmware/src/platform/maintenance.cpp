#include "runtime.h"
#include "telemetry_options.h"
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <mbedtls/sha256.h>
#include <string.h>

// Arduino's weak default auto-confirms pending images before setup(). The C
// linkage is required to override the actual installed SDK symbol.
extern "C" bool verifyRollbackLater() { return true; }

namespace {
void otaState(const char *state) {
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  strlcpy(runtime.otaState, state, sizeof(runtime.otaState));
  xSemaphoreGive(stateMutex);
  Serial.printf("OTA: %s\n", state);
}
bool credential(const String &value, size_t maximum, bool emptyAllowed = false) {
  if ((!value.length() && !emptyAllowed) || value.length() > maximum) return false;
  for (size_t i = 0; i < value.length(); ++i) if (static_cast<uint8_t>(value[i]) < 32 || value[i] == 127) return false;
  return true;
}
bool hexDigest(const char *value) {
  if (strlen(value) != 64) return false;
  for (size_t i = 0; i < 64; ++i) if (!isxdigit(static_cast<unsigned char>(value[i]))) return false;
  return true;
}
void command(char *line) {
  if (!strcmp(line, "HELP")) {
    Serial.println("STATUS | SET ssid/password/apiKey/apiUrl/deviceId value | REBOOT");
    Serial.println("INIT_STORAGE ERASE_CONFIRM (unmounted only; destroys filesystem) | OTA <SHA256> (opt-in)");
  } else if (!strcmp(line, "STATUS")) {
    const auto s = stateSnapshot();
    Serial.printf("storage=%u depth=%u/%u dropped=%u failures=%u corrupt=%u sensorFailures=%u config=%u identity=%u ota=%s\n",
      s.storageReady, s.queueDepth, unsigned(reliability::kCapacity), s.dropped, s.storageFailures, s.corrupt, s.sensorFailures,
      s.appliedConfig.version, s.identityReady, s.otaState);
  } else if (!strcmp(line, "INIT_STORAGE ERASE_CONFIRM")) {
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    if (runtime.storageStarted && !runtime.storageMounted) runtime.initializeStorage = true;
    else Serial.println("Refused: filesystem is mounted. Initialization is for fresh/recovery installations only.");
    xSemaphoreGive(stateMutex);
  } else if (!strcmp(line, "REBOOT")) {
    Serial.println("Reboot requested; up to four uncommitted RAM samples may be lost."); delay(100); ESP.restart();
  } else if (!strncmp(line, "OTA ", 4)) {
    if (!OTA_ENABLED || !hexDigest(line + 4)) { Serial.println("OTA disabled or invalid digest."); return; }
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    strlcpy(runtime.otaSha, line + 4, sizeof(runtime.otaSha)); runtime.otaRequested = true;
    xSemaphoreGive(stateMutex);
    Serial.println("Explicit OTA request queued.");
  } else if (!strncmp(line, "SET ", 4)) {
    char *value = strchr(line + 4, ' ');
    if (!value) { Serial.println("SET requires field and value."); return; }
    *value++ = '\0'; const char *field = line + 4;
    bool valid = false;
    if (!strcmp(field, "ssid")) valid = credential(value, 32);
    else if (!strcmp(field, "password")) valid = credential(value, 63, true);
    else if (!strcmp(field, "apiKey")) valid = credential(value, 256);
    else if (!strcmp(field, "apiUrl")) valid = reliability::validUrl(value, ALLOW_HTTP) && String(value).endsWith("/api/v1/telemetry");
    else if (!strcmp(field, "deviceId")) {
      // A new device identity with an old queue would require the old device's
      // credential. Provision before initializing storage; never strand it.
      const auto state = stateSnapshot();
      valid = reliability::validDeviceId(value) && state.storageStarted && !state.storageMounted;
    }
    if (!valid) { Serial.println("Invalid field/value or deviceId change requires uninitialized storage."); return; }
    Preferences nvs;
    bool ok = nvs.begin("tt-settings", false);
    if (ok) {
      ok = nvs.putString(field, value) == strlen(value) && nvs.isKey(field) && nvs.getString(field) == value;
      nvs.end();
    }
    Serial.println(ok ? "Saved. REBOOT to apply." : "Settings write failed.");
  } else if (*line) Serial.println("Unknown command; HELP lists commands.");
}
}

bool loadSettingsAndIdentity() {
  settings.ssid = WIFI_SSID; settings.password = WIFI_PASSWORD;
  settings.apiUrl = API_URL; settings.apiKey = API_KEY; settings.deviceId = DEVICE_ID;
  settings.ca = ROOT_CA; settings.allowHttp = ALLOW_HTTP;
  Preferences preferences;
  if (preferences.begin("tt-settings", false)) {
    if (preferences.isKey("ssid")) settings.ssid = preferences.getString("ssid", settings.ssid);
    if (preferences.isKey("password")) settings.password = preferences.getString("password", settings.password);
    if (preferences.isKey("apiUrl")) settings.apiUrl = preferences.getString("apiUrl", settings.apiUrl);
    if (preferences.isKey("apiKey")) settings.apiKey = preferences.getString("apiKey", settings.apiKey);
    if (preferences.isKey("deviceId")) settings.deviceId = preferences.getString("deviceId", settings.deviceId);
    preferences.end();
  }
  settings.credentialsValid = reliability::validDeviceId(settings.deviceId.c_str()) && credential(settings.apiKey, 256) &&
      credential(settings.ssid, 32, true) && credential(settings.password, 63, true);
  if (!settings.credentialsValid) return false;
  // Starting Wi-Fi enables the hardware entropy source for the installation
  // nonce. The persisted counter, not per-boot randomness, prevents reuse.
  WiFi.mode(WIFI_STA);
  if (!preferences.begin("tt-identity", false)) return false;
  uint64_t installation = preferences.getULong64("install", 0);
  if (!installation) {
    esp_fill_random(&installation, sizeof(installation));
    if (!installation || preferences.putULong64("install", installation) != sizeof(installation) || preferences.getULong64("install", 0) != installation) {
      preferences.end(); return false;
    }
  }
  const uint64_t previous = preferences.getULong64("boots", 0);
  if (previous == UINT64_MAX) { preferences.end(); return false; }
  const uint64_t boot = previous + 1;
  const bool ok = preferences.putULong64("boots", boot) == sizeof(boot) && preferences.getULong64("boots", 0) == boot;
  preferences.end();
  if (!ok) return false;
  snprintf(bootId, sizeof(bootId), "%012llx-%016llx-%016llx", ESP.getEfuseMac(), installation, boot);
  return true;
}

void maintenanceSerial() {
  static char line[512] = {}; static size_t length = 0; static bool overflow = false;
  // Bound work per loop even if an attached terminal floods the serial port.
  for (unsigned n = 0; n < 64 && Serial.available(); ++n) {
    const char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (!overflow) { line[length] = '\0'; command(line); }
      else Serial.println("Command too long.");
      memset(line, 0, sizeof(line)); length = 0; overflow = false;
    } else if (length + 1 < sizeof(line)) line[length++] = c;
    else overflow = true;
  }
}

void checkBootHealth() {
  static bool checked = false, inspected = false, pending = false, fallback = false;
  if (checked) return;
  if (!inspected) {
    inspected = true;
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    pending = running && esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
    fallback = esp_ota_check_rollback_is_possible();
    xSemaphoreTake(stateMutex, portMAX_DELAY);
    runtime.rollbackAvailable = fallback;
    if (!pending) runtime.bootProbation = false;
    xSemaphoreGive(stateMutex);
    if (!pending) { checked = true; return; }
    otaState("boot-probation");
  }
  const auto s = stateSnapshot();
  const bool localReady = s.identityReady && s.storageReady && s.storageStarted && s.networkStarted && s.acquisitionStarted &&
    reliability::validConfig(s.appliedConfig) && ESP.getFreeHeap() >= 20000;
  const reliability::BootHealth health{s.bootProbationStartedMs, s.acquisitionProgressMs, s.storageProgressMs, s.networkProgressMs, localReady};
  const auto decision = reliability::evaluateBootHealth(uptimeMs(), health);
  if (decision == reliability::BootDecision::wait) return;
  checked = true;
  if (decision == reliability::BootDecision::confirm) {
    otaState(esp_ota_mark_app_valid_cancel_rollback() == ESP_OK ? "boot-confirmed" : "confirm-failed");
  } else if (fallback) {
    otaState("rolling-back");
    const esp_err_t error = esp_ota_mark_app_invalid_rollback_and_reboot();
    if (error != ESP_OK) otaState("rollback-failed");
  } else otaState("no-fallback-unconfirmed");
  xSemaphoreTake(stateMutex, portMAX_DELAY); runtime.bootProbation = false; xSemaphoreGive(stateMutex);
}

void performOta(const char *expectedSha) {
  if (!OTA_ENABLED || !hexDigest(expectedSha) || !reliability::validUrl(OTA_URL, false) ||
      !OTA_ROOT_CA[0] || !clockSynced() || !stateSnapshot().storageReady || !credential(OTA_TOKEN, 256, true)) {
    otaState("precondition-failed"); return;
  }
  esp_ota_img_states_t state;
  const auto *running = esp_ota_get_running_partition();
  const auto *target = esp_ota_get_next_update_partition(nullptr);
  if (!running || !target || target == running ||
      (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)) {
    otaState("slot-unavailable"); return;
  }
  WiFiClientSecure tls; tls.setCACert(OTA_ROOT_CA); tls.setHandshakeTimeout(8);
  HTTPClient http; http.setConnectTimeout(5000); http.setTimeout(5000); http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(tls, OTA_URL)) { otaState("connect-failed"); return; }
  // This separate optional credential is never the telemetry device bearer.
  if (OTA_TOKEN[0]) http.addHeader("Authorization", String("Bearer ") + OTA_TOKEN);
  const int status = http.GET(); const int length = http.getSize();
  if (status != 200 || length <= 0 || static_cast<size_t>(length) > target->size || !Update.begin(length, U_FLASH)) {
    http.end(); otaState("image-size-or-http-failed"); return;
  }
  otaState("downloading");
  mbedtls_sha256_context hash; mbedtls_sha256_init(&hash); mbedtls_sha256_starts_ret(&hash, 0);
  uint8_t buffer[1024]; size_t received = 0; bool ok = true;
  const uint64_t deadline = uptimeMs() + 180000; uint64_t lastData = uptimeMs();
  WiFiClient *stream = http.getStreamPtr();
  while (received < static_cast<size_t>(length) && uptimeMs() < deadline && uptimeMs() - lastData < 10000) {
    const int available = stream->available();
    if (available > 0) {
      const size_t amount = min(sizeof(buffer), min(static_cast<size_t>(available), static_cast<size_t>(length) - received));
      const int count = stream->read(buffer, amount);
      if (count <= 0 || mbedtls_sha256_update_ret(&hash, buffer, count) != 0 || Update.write(buffer, count) != static_cast<size_t>(count)) { ok = false; break; }
      received += count; lastData = uptimeMs();
    }
    esp_task_wdt_reset(); delay(1);
  }
  uint8_t digest[32]; ok = mbedtls_sha256_finish_ret(&hash, digest) == 0 && ok;
  mbedtls_sha256_free(&hash); http.end();
  char actual[65]; for (size_t i = 0; i < 32; ++i) snprintf(actual + 2 * i, 3, "%02x", digest[i]);
  ok = ok && received == static_cast<size_t>(length) && strcasecmp(actual, expectedSha) == 0;
  // Verify the expected trusted SHA256 BEFORE Update.end() selects a boot slot.
  if (!ok) { Update.abort(); otaState("digest-or-stream-failed"); return; }
  if (!Update.end(false) || !Update.isFinished()) { Update.abort(); otaState("image-validation-failed"); return; }
  otaState("ready-reboot"); delay(200); ESP.restart();
}
