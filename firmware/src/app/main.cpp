#include <Arduino.h>
#include <esp_task_wdt.h>
#include <math.h>
#include <time.h>
#include "sensor_adapter.h"
#include "logger_config.h"
#include "telemetry_publisher.h"
#include "runtime.h"

namespace {
void acquisitionTask(void *) {
  esp_task_wdt_add(nullptr);
  SensorAdapter sensor(logger_config::kDhtPin); sensor.begin();
  auto config = stateSnapshot().desiredConfig;
  MeasurementFilter filter(config.emaAlpha);
  AlarmDebouncer alarm(config.debounceSamples);
  TelemetryPublisher publisher;
  uint32_t nextSequence = 0;
  uint64_t nextSample = uptimeMs() + logger_config::kSensorWarmupMs;
  xSemaphoreTake(stateMutex, portMAX_DELAY); runtime.acquisitionStarted = true; xSemaphoreGive(stateMutex);
  for (;;) {
    esp_task_wdt_reset();
    xSemaphoreTake(stateMutex, portMAX_DELAY); runtime.acquisitionProgressMs = uptimeMs(); xSemaphoreGive(stateMutex);
    if (uptimeMs() < nextSample) { delay(50); continue; }
    const auto desired = stateSnapshot().desiredConfig;
    if (desired.version != config.version) {
      config = desired; filter = MeasurementFilter(config.emaAlpha); alarm = AlarmDebouncer(config.debounceSamples);
    }
    xSemaphoreTake(stateMutex, portMAX_DELAY); runtime.appliedConfig = config; xSemaphoreGive(stateMutex);
    // One conversion per paced opportunity is also the retry policy. A failed
    // conversion retries at the next configured interval (minimum 2 seconds).
    const auto raw = sensor.read(1, 2000, config.temperatureLow, config.temperatureHigh);
    const uint64_t sampledUptime = uptimeMs();
    const time_t sampledAt = clockSynced() ? time(nullptr) : 0;
    TemperatureSample calibrated = raw;
    if (raw.valid && isMeasurementPlausible(raw.temperatureC, raw.humidityPercent)) {
      calibrated.temperatureC += config.temperatureOffset; calibrated.humidityPercent += config.humidityOffset;
    } else calibrated.valid = false;
    auto measurement = filter.update(calibrated, config.temperatureLow, config.temperatureHigh, config.hysteresisC, alarm);
    measurement.rawTemperatureC = raw.temperatureC; measurement.rawHumidityPercent = raw.humidityPercent;
    if (!measurement.valid) {
      xSemaphoreTake(stateMutex, portMAX_DELAY); ++runtime.sensorFailures; xSemaphoreGive(stateMutex);
      Serial.println("Sensor invalid; smoothing and pending alarm reset.");
    } else if (stateSnapshot().identityReady) {
      uint32_t sequence;
      if (!reliability::takeSequence(nextSequence, sequence)) {
        // A new persisted boot counter is required before sequence reuse.
        Serial.println("Sequence exhausted; restarting into a new identity epoch."); delay(100); ESP.restart();
      }
      publisher.publish(measurement, sequence, sampledUptime, sampledAt);
    }
    // Schedule from completion: retries never return a cached <2s DHT value,
    // and missed deadlines never cause bursts of catch-up reads.
    nextSample = sampledUptime + config.sampleIntervalMs;
    delay(1);
  }
}
}

void setup() {
  Serial.begin(115200);
  stateMutex = xSemaphoreCreateMutex();
  incomingSamples = xQueueCreate(4, sizeof(Payload));
  outgoingRecords = xQueueCreate(1, sizeof(reliability::Record));
  acknowledgedRecords = xQueueCreate(1, sizeof(uint64_t));
  configUpdates = xQueueCreate(1, sizeof(reliability::DeviceConfig));
  if (!stateMutex || !incomingSamples || !outgoingRecords || !acknowledgedRecords || !configUpdates) {
    Serial.println("Fatal: task queue allocation failed."); delay(1000); ESP.restart();
  }
  esp_task_wdt_init(30, true);
  esp_task_wdt_add(nullptr);
  runtime.identityReady = loadSettingsAndIdentity();
  loadConfig(runtime.desiredConfig); runtime.appliedConfig = runtime.desiredConfig;
  runtime.bootProbationStartedMs = uptimeMs();
  const bool tasksCreated = xTaskCreate(storageTask, "storage", 16384, nullptr, 1, nullptr) == pdPASS &&
    xTaskCreate(networkTask, "network", 16384, nullptr, 1, nullptr) == pdPASS &&
    xTaskCreate(acquisitionTask, "acquire", 8192, nullptr, 2, nullptr) == pdPASS;
  if (!tasksCreated) Serial.println("Task creation failed; boot health will reject this image.");
  Serial.println("Climate 2.0 | serial STATUS, HELP | readings every 10s by default");
}
void loop() {
  esp_task_wdt_reset(); maintenanceSerial(); checkBootHealth(); delay(20);
}
