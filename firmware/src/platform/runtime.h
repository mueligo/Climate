#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include "reliability.h"

constexpr char kFirmwareVersion[] = "2.0.0";
struct Settings {
  String ssid, password, deviceId, apiUrl, apiKey;
  const char *ca = nullptr;
  bool allowHttp = false;
  bool credentialsValid = false;
};
struct RuntimeState {
  reliability::DeviceConfig desiredConfig, appliedConfig;
  uint32_t dropped = 0, storageFailures = 0, corrupt = 0, sensorFailures = 0;
  uint32_t queueDepth = 0;
  bool storageReady = false, storageMounted = false, identityReady = false, rollbackAvailable = false;
  bool storageStarted = false, acquisitionStarted = false, networkStarted = false;
  bool bootProbation = true;
  uint64_t bootProbationStartedMs = 0, acquisitionProgressMs = 0, storageProgressMs = 0, networkProgressMs = 0;
  bool initializeStorage = false, otaRequested = false;
  char otaSha[65] = {}, otaState[32] = "idle";
};
extern Settings settings;
extern RuntimeState runtime;
extern SemaphoreHandle_t stateMutex;
extern char bootId[64];
extern QueueHandle_t incomingSamples, outgoingRecords, acknowledgedRecords, configUpdates;
struct Payload { char text[reliability::kPayloadSize]; };
uint64_t uptimeMs();
bool clockSynced();
void startClockSync();
RuntimeState stateSnapshot();
void addDiagnostics(JsonObject object, const RuntimeState &state);
bool loadConfig(reliability::DeviceConfig &config);
bool saveConfig(const reliability::DeviceConfig &config);
bool loadSettingsAndIdentity();
void maintenanceSerial();
void performOta(const char *sha);
void checkBootHealth();
void storageTask(void *);
void networkTask(void *);
