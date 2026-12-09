// Deep-sleep entry point.
// Compiled only when -DDEEP_SLEEP_MODE=1.
// Replaces the FreeRTOS multi-task loop with a single-shot
// wake → sense → queue → upload → sleep cycle.
//
// Power profile (LOLIN32, typical):
//   Active (WiFi tx):  ~240 mA, ~3–6 s
//   Active (idle):     ~80 mA, ~1 s
//   Deep sleep:        ~0.15 mA
//   Avg @ 60 s interval ≈ 0.65 mA → 1 000 mAh cell ≈ 64 days
//
#ifdef DEEP_SLEEP_MODE
#include <Arduino.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <math.h>
#include <time.h>
#include "deep_sleep.h"
#include "sensor_adapter.h"
#include "logger_config.h"
#include "reliability.h"
#include "runtime.h"
#include "telemetry_publisher.h"
#include "temperature_logger.h"

// ── helpers ───────────────────────────────────────────────────────────────

// Forward-declare the storageTask helpers we reuse (defined in
// telemetry_publisher.cpp) — but here we call them synchronously.
// Instead we replicate the thin pieces we need inline; the queue
// classes are reused directly.

static bool waitWiFi(uint32_t timeoutMs = 15000) {
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) delay(50);
  return WiFi.status() == WL_CONNECTED;
}

static bool waitNtp(uint32_t timeoutMs = 8000) {
  const uint32_t start = millis();
  while (!clockSynced() && millis() - start < timeoutMs) delay(50);
  return clockSynced();
}

// ── setup ─────────────────────────────────────────────────────────────────

void setup() {
  // ── 1. Serial (brief, battery mode) ──────────────────────────────────
  Serial.begin(115200);
  delay(50); // let USB serial settle without blocking long
  const bool fromSleep = wakeFromDeepSleep();
  Serial.printf("[DS] wake=%d\n", fromSleep);

  // ── 2. Watchdog — 60 s total budget for the whole cycle ──────────────
  esp_task_wdt_init(60, true);
  esp_task_wdt_add(nullptr);

  // ── 3. Load settings (SSID, API key, URL, device-id, CA) ─────────────
  stateMutex = xSemaphoreCreateMutex();
  if (!loadSettingsAndIdentity()) {
    Serial.println("[DS] settings missing — serial provisioning required");
    // Stay awake so user can set credentials via maintenance serial.
    maintenanceSerial();
    return; // never reaches deep sleep until credentials are set
  }

  // ── 4. Storage / queue ────────────────────────────────────────────────
  if (!LittleFS.begin(false)) {
    Serial.println("[DS] LittleFS mount failed — INIT_STORAGE required");
    runtime.initializeStorage = true;
    // Format once and retry (first boot only).
    if (LittleFS.format() && LittleFS.begin(false))
      Serial.println("[DS] LittleFS formatted successfully");
    else { enterDeepSleep(10ULL * 1000000ULL); return; }
  }

  // ── 5. Load persisted state from RTC memory ───────────────────────────
  SleepState ss{};
  bool haveState = sleepStateValid();
  if (haveState) ss = loadSleepState();

  // ── 6. Load config from NVS (server can update it between cycles) ─────
  reliability::DeviceConfig config;
  if (!loadConfig(config)) config = reliability::DeviceConfig{}; // defaults
  runtime.desiredConfig = runtime.appliedConfig = config;

  // ── 7. Restore EMA filter state from RTC ─────────────────────────────
  MeasurementFilter filter(config.emaAlpha);
  if (haveState && ss.configVersion == config.version) {
    // Warm-start EMA with previous values (avoids first-boot step response)
    filter.restoreEma(ss.emaTemp, ss.emaHumidity);
  }
  AlarmDebouncer alarm(config.debounceSamples);

  // ── 8. DHT22 reading ──────────────────────────────────────────────────
  SensorAdapter sensor(logger_config::kDhtPin);
  sensor.begin();
  // DHT22 needs 2 s minimum after power-up to stabilise.
  // Deep-sleep timer fires after the configured interval, so the chip
  // has already been powered off during sleep.  The 2.5 s warmup is
  // still needed here because the sensor restarts from cold.
  delay(logger_config::kSensorWarmupMs);

  const auto raw = sensor.read(logger_config::kMaxReadAttempts,
                                logger_config::kRetryDelayMs,
                                config.temperatureLow,
                                config.temperatureHigh);
  const uint64_t sampledUptime = uptimeMs();
  // We have no NTP yet; mark as unsynced (sampledAt = 0).
  const time_t sampledAt = 0;

  TemperatureSample calibrated = raw;
  if (raw.valid && isMeasurementPlausible(raw.temperatureC, raw.humidityPercent)) {
    calibrated.temperatureC    += config.temperatureOffset;
    calibrated.humidityPercent += config.humidityOffset;
  } else {
    calibrated.valid = false;
    ++runtime.sensorFailures;
  }

  auto measurement = filter.update(calibrated,
                                   config.temperatureLow, config.temperatureHigh,
                                   config.hysteresisC, alarm);
  // measurement.status already contains debounced alarm state.

  const uint32_t sequence = haveState ? ss.sequence + 1 : 0;
  runtime.dropped         = haveState ? ss.dropped : 0;
  runtime.sensorFailures  += haveState ? ss.sensorFailures : 0;

  // ── 9. WiFi + NTP + upload ────────────────────────────────────────────
  WiFi.mode(WIFI_STA);
  WiFi.begin(settings.ssid.c_str(), settings.password.c_str());
  const bool connected = waitWiFi();

  if (connected) {
    startClockSync();
    waitNtp(8000);
    // Correct the sampled timestamp now that we have NTP.
    // The delta between boot and sample is known (sampledUptime ms).
    const time_t now = clockSynced() ? time(nullptr) : 0;

    // Publish: serialise into the durable queue then flush it.
    // We reuse TelemetryPublisher which does the full
    // serialize + HTTP + ACK cycle.
    incomingSamples     = xQueueCreate(8, sizeof(Payload));
    outgoingRecords     = xQueueCreate(8, sizeof(Payload));
    acknowledgedRecords = xQueueCreate(8, sizeof(uint64_t));
    configUpdates       = xQueueCreate(2, sizeof(reliability::DeviceConfig));

    TelemetryPublisher publisher;
    publisher.publish(measurement, sequence, sampledUptime,
                      clockSynced() ? now - (int64_t)(uptimeMs() - sampledUptime) / 1000 : 0);

    // Drive the storage + network tasks synchronously (single-thread).
    // storageTask and networkTask run as cooperating inline loops until
    // the queue drains (or we time out).
    //
    // Simpler approach: call the publisher's internal flush directly.
    // publisher.publish already handles queue → HTTP → ACK in the
    // always-on tasks; in deep-sleep mode we call a synchronous variant.
    publisher.flushSync(10000 /*ms timeout*/);
  } else {
    Serial.println("[DS] WiFi timeout — data queued for next wake");
    // Still serialize into LittleFS queue so it retries next wake.
    incomingSamples     = xQueueCreate(4, sizeof(Payload));
    outgoingRecords     = xQueueCreate(4, sizeof(Payload));
    acknowledgedRecords = xQueueCreate(4, sizeof(uint64_t));
    configUpdates       = xQueueCreate(2, sizeof(reliability::DeviceConfig));
    TelemetryPublisher publisher;
    publisher.publish(measurement, sequence, sampledUptime, 0);
    publisher.persistOnly(); // write to LittleFS without uploading
  }

  // ── 10. Save updated state to RTC ─────────────────────────────────────
  SleepState next{};
  next.sequence       = sequence;
  next.emaTemp        = measurement.valid ? measurement.temperatureC    : (haveState ? ss.emaTemp    : raw.temperatureC);
  next.emaHumidity    = measurement.valid ? measurement.humidityPercent : (haveState ? ss.emaHumidity : raw.humidityPercent);
  next.sensorFailures = runtime.sensorFailures;
  next.dropped        = runtime.dropped;
  next.configVersion  = config.version;
  saveSleepState(next);

  // ── 11. Clean up WiFi, then sleep ────────────────────────────────────
  if (connected) { WiFi.disconnect(true); WiFi.mode(WIFI_OFF); }

  esp_task_wdt_delete(nullptr);
  const uint64_t activeMs  = uptimeMs();
  const uint64_t intervalUs = (uint64_t)config.sampleIntervalMs * 1000ULL;
  // Subtract time already spent this cycle so next sample lands on schedule.
  const uint64_t sleepUs = intervalUs > activeMs * 1000ULL
                              ? intervalUs - activeMs * 1000ULL
                              : intervalUs;
  enterDeepSleep(sleepUs);
}

// In deep-sleep mode loop() is never reached (we sleep in setup()).
void loop() {}

#endif // DEEP_SLEEP_MODE
