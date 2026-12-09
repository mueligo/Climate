#pragma once
#include "reliability.h"
#include "wire_protocol.h"
#include <cstring>
#include <limits>
#include <vector>
using namespace reliability;

bool exampleSerializedReading(char *output, size_t capacity) {
  StaticJsonDocument<1024> doc;
  doc["uptimeMs"] = 10005; doc["rssi"] = -55; doc["freeHeap"] = 100000;
  doc["queueDepth"] = 1; doc["droppedReadings"] = 0; doc["sensorFailures"] = 0;
  doc["firmwareVersion"] = "2.0.0"; doc["configVersion"] = 2; doc["clockSynced"] = true;
  doc["resetReason"] = "1"; doc["storageFailures"] = 0; doc["corruptRecords"] = 0;
  doc["queueCapacity"] = 256; doc["sampleIntervalMs"] = 10000; doc["storageReady"] = true;
  doc["rollbackAvailable"] = false; doc["otaState"] = "idle";
  WireReading reading{"fixture-device", "aabbccddeeff-0123456789abcdef-0000000000000001", 3,
    24.5F, 51.25F, 24, 50.25F, "OK", 10000, "2026-09-18T00:00:00Z"};
  return serializeReading(reading, doc.as<JsonObjectConst>(), output, capacity);
}
void test_actual_reading_serialization_is_immutable_and_bounded() {
  char output[kPayloadSize]; TEST_ASSERT_TRUE(exampleSerializedReading(output, sizeof(output)));
  StaticJsonDocument<2048> doc; TEST_ASSERT_FALSE(bool(deserializeJson(doc, output)));
  TEST_ASSERT_EQUAL_STRING("fixture-device", doc["deviceId"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("synced", doc["timeQuality"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("2026-09-18T00:00:00Z", doc["sampledAt"].as<const char *>());
  TEST_ASSERT_FLOAT_WITHIN(.001F, 24, doc["rawTemperatureC"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(.001F, 24.5F, doc["temperatureC"].as<float>());
  TEST_ASSERT_FALSE(doc.containsKey("delivery"));
  TEST_ASSERT_FALSE(exampleSerializedReading(output, 64));
}

class MemoryStorage : public Storage {
public:
  std::vector<Record> records = std::vector<Record>(kCapacity);
  bool present[kCapacity] = {};
  Checkpoint checkpoints[2] = {};
  bool cpPresent[2] = {};
  bool failWrite = false, tearWrite = false, tearCheckpoint = false, falseFailure = false;
  bool readRecord(size_t i, Record &r) override { if (!present[i]) return false; r = records[i]; return true; }
  bool writeRecord(size_t i, const Record &r) override {
    if (failWrite) return false;
    present[i] = true; records[i] = r;
    if (tearWrite) records[i].payload[3] ^= 1;
    return !tearWrite && !falseFailure;
  }
  bool readCheckpoint(size_t i, Checkpoint &c) override { if (!cpPresent[i]) return false; c = checkpoints[i]; return true; }
  bool writeCheckpoint(size_t i, const Checkpoint &c) override {
    cpPresent[i] = true; checkpoints[i] = c;
    if (tearCheckpoint) checkpoints[i].crc ^= 1;
    return !tearCheckpoint;
  }
};
void test_invalid_interrupts_debounce_and_filter_history() {
  AlarmDebouncer alarm(2);
  TEST_ASSERT_EQUAL(TemperatureStatus::kNormal, alarm.update(TemperatureStatus::kHigh));
  alarm.update(TemperatureStatus::kInvalid);
  TEST_ASSERT_EQUAL(TemperatureStatus::kNormal, alarm.update(TemperatureStatus::kHigh));
  MeasurementFilter filter(.35F);
  TemperatureSample high{40, 40, TemperatureStatus::kHigh, 1, true};
  TemperatureSample normal{24, 60, TemperatureStatus::kNormal, 1, true};
  TemperatureSample invalid{NAN, NAN, TemperatureStatus::kInvalid, 1, false};
  AlarmDebouncer pipelineAlarm(2);
  filter.update(high, 18, 30, 1, pipelineAlarm);
  filter.update(invalid, 18, 30, 1, pipelineAlarm);
  const auto recovered = filter.update(normal, 18, 30, 1, pipelineAlarm);
  TEST_ASSERT_TRUE(recovered.valid); TEST_ASSERT_FALSE(recovered.filtered);
  TEST_ASSERT_FLOAT_WITHIN(.001F, 24, recovered.temperatureC);
  TEST_ASSERT_FLOAT_WITHIN(.001F, 60, recovered.humidityPercent);
  TEST_ASSERT_EQUAL(TemperatureStatus::kNormal, recovered.status);
}
void test_complete_filter_pipeline_and_plausibility() {
  AlarmDebouncer alarm(2); MeasurementFilter filter(.5F);
  TemperatureSample a{25, 50, TemperatureStatus::kNormal, 1, true};
  auto first = filter.update(a, 18, 30, 1, alarm);
  a.temperatureC = 27; filter.update(a, 18, 30, 1, alarm);
  a.temperatureC = 80; const auto third = filter.update(a, 18, 30, 1, alarm);
  TEST_ASSERT_FALSE(first.filtered); TEST_ASSERT_TRUE(third.filtered);
  TEST_ASSERT_FLOAT_WITHIN(.001F, 26.5F, third.temperatureC);
  TEST_ASSERT_FLOAT_WITHIN(.001F, 80, third.rawTemperatureC);
  a.humidityPercent = 101;
  TEST_ASSERT_FALSE(filter.update(a, 18, 30, 1, alarm).valid);
  TEST_ASSERT_FALSE(isMeasurementPlausible(81, 50));
  TEST_ASSERT_FALSE(isMeasurementPlausible(20, -1));
}
void test_persistent_queue_replays_immutable_identity() {
  MemoryStorage store;
  const char *payload = "{\"bootId\":\"original-boot\",\"sequence\":4,\"sampledUptimeMs\":3000}";
  DurableQueue first(store); TEST_ASSERT_TRUE(first.recover());
  TEST_ASSERT_TRUE(first.append(payload, strlen(payload)));
  Record r{}; TEST_ASSERT_TRUE(first.peek(r)); TEST_ASSERT_EQUAL_STRING(payload, r.payload);
  TEST_ASSERT_TRUE(first.acknowledge(r.ordinal));
  DurableQueue reboot(store); TEST_ASSERT_TRUE(reboot.recover());
  TEST_ASSERT_EQUAL(1, reboot.depth()); TEST_ASSERT_TRUE(reboot.peek(r));
  TEST_ASSERT_EQUAL_STRING(payload, r.payload);
  TEST_ASSERT_TRUE(reboot.acknowledge(r.ordinal)); TEST_ASSERT_TRUE(reboot.checkpoint());
  DurableQueue again(store); TEST_ASSERT_TRUE(again.recover()); TEST_ASSERT_EQUAL(0, again.depth());
}
void test_queue_full_does_not_overwrite_and_wraps_after_ack() {
  MemoryStorage store; DurableQueue queue(store); queue.recover(); Record r{};
  for (size_t i = 0; i < kCapacity; ++i) TEST_ASSERT_TRUE(queue.append("{}", 2));
  TEST_ASSERT_FALSE(queue.append("lost", 4)); TEST_ASSERT_EQUAL(1, queue.dropped);
  TEST_ASSERT_TRUE(queue.peek(r)); TEST_ASSERT_EQUAL_UINT64(1, r.ordinal);
  TEST_ASSERT_FALSE(queue.acknowledge(2));
  TEST_ASSERT_TRUE(queue.acknowledge(1));
  TEST_ASSERT_TRUE(queue.append("{\"wrapped\":true}", 16));
  DurableQueue reboot(store); reboot.recover(); TEST_ASSERT_EQUAL(kCapacity, reboot.depth());
  TEST_ASSERT_TRUE(reboot.peek(r)); TEST_ASSERT_EQUAL_UINT64(2, r.ordinal);
}
void test_torn_append_is_counted_and_recovery_retains_good_records() {
  MemoryStorage store; DurableQueue queue(store); queue.recover();
  TEST_ASSERT_TRUE(queue.append("{\"good\":1}", 10));
  store.tearWrite = true; TEST_ASSERT_FALSE(queue.append("{\"torn\":2}", 10));
  TEST_ASSERT_EQUAL(1, queue.writeFailures); TEST_ASSERT_FALSE(queue.writable());
  store.tearWrite = false; DurableQueue reboot(store); reboot.recover();
  TEST_ASSERT_EQUAL(1, reboot.corrupt); TEST_ASSERT_EQUAL(1, reboot.depth());
  Record r{}; TEST_ASSERT_TRUE(reboot.peek(r)); TEST_ASSERT_EQUAL_STRING("{\"good\":1}", r.payload);
}
void test_write_reached_flash_but_failed_return_does_not_reuse_ordinal() {
  MemoryStorage store; DurableQueue queue(store); queue.recover();
  store.falseFailure = true; TEST_ASSERT_FALSE(queue.append("{\"first\":1}", 11));
  store.falseFailure = false; TEST_ASSERT_FALSE(queue.append("{\"second\":2}", 12));
  DurableQueue reboot(store); reboot.recover(); TEST_ASSERT_EQUAL(1, reboot.depth());
  TEST_ASSERT_TRUE(reboot.append("{\"second\":2}", 12));
  Record r{}; reboot.peek(r); TEST_ASSERT_EQUAL_STRING("{\"first\":1}", r.payload);
}
void test_torn_ack_falls_back_and_never_reclaims_uncheckpointed_slot() {
  MemoryStorage store; DurableQueue queue(store); queue.recover(); Record r{};
  for (size_t i = 0; i < kCapacity; ++i) TEST_ASSERT_TRUE(queue.append("{}", 2));
  queue.peek(r); queue.acknowledge(r.ordinal); TEST_ASSERT_TRUE(queue.checkpoint());
  TEST_ASSERT_TRUE(queue.append("{}", 2));
  queue.peek(r); TEST_ASSERT_EQUAL_UINT64(2, r.ordinal); queue.acknowledge(r.ordinal);
  store.tearCheckpoint = true; TEST_ASSERT_FALSE(queue.append("{}", 2));
  DurableQueue reboot(store); reboot.recover(); TEST_ASSERT_EQUAL(1, reboot.corrupt);
  TEST_ASSERT_EQUAL(kCapacity, reboot.depth()); TEST_ASSERT_TRUE(reboot.peek(r)); TEST_ASSERT_EQUAL_UINT64(2, r.ordinal);
}
void test_crc_detects_payload_identity_and_length_corruption() {
  MemoryStorage store; DurableQueue queue(store); queue.recover(); queue.append("{}", 2);
  Record r{}; queue.peek(r); TEST_ASSERT_TRUE(validRecord(r));
  r.ordinal ^= 1; TEST_ASSERT_FALSE(validRecord(r)); queue.peek(r);
  r.length = kPayloadSize; TEST_ASSERT_FALSE(validRecord(r));
  store.records[1].payload[0] ^= 1;
  TEST_ASSERT_FALSE(queue.peek(r)); TEST_ASSERT_FALSE(queue.peek(r)); TEST_ASSERT_EQUAL(1, queue.corrupt);
}
void test_backoff_caps_and_identity_rollover_is_explicit() {
  TEST_ASSERT_EQUAL(2000, retryDelay(1, 0, false));
  TEST_ASSERT_EQUAL(256000, retryDelay(255, 0, false));
  TEST_ASSERT_GREATER_OR_EQUAL(300000, retryDelay(1, UINT32_MAX, true));
  TEST_ASSERT_LESS_OR_EQUAL(375000, retryDelay(255, UINT32_MAX, true));
  uint32_t next = UINT32_MAX - 1, sequence;
  TEST_ASSERT_TRUE(takeSequence(next, sequence)); TEST_ASSERT_EQUAL_UINT32(UINT32_MAX - 1, sequence);
  TEST_ASSERT_FALSE(takeSequence(next, sequence));
}
void test_config_bounds_and_url_restrictions() {
  DeviceConfig c; TEST_ASSERT_TRUE(validConfig(c));
  c.sampleIntervalMs = 1999; TEST_ASSERT_FALSE(validConfig(c)); c.sampleIntervalMs = 2000;
  c.hysteresisC = 10; c.temperatureHigh = 28; TEST_ASSERT_FALSE(validConfig(c));
  c = DeviceConfig{}; c.emaAlpha = NAN; TEST_ASSERT_FALSE(validConfig(c));
  c = DeviceConfig{}; c.humidityOffset = 21; TEST_ASSERT_FALSE(validConfig(c));
  TEST_ASSERT_TRUE(validUrl("https://example.test/api/v1/telemetry", false));
  TEST_ASSERT_FALSE(validUrl("http://localhost:3000/api/v1/telemetry", false));
  TEST_ASSERT_TRUE(validUrl("http://localhost:3000/api/v1/telemetry", true));
  TEST_ASSERT_FALSE(validUrl("https://key@example.test/x", false));
  TEST_ASSERT_FALSE(validUrl("https://example.test/x\r\nheader", false));
  TEST_ASSERT_FALSE(validUrl("ftp://example.test/x", true));
  TEST_ASSERT_FALSE(validDeviceId("invalid?device"));
}
void test_ack_requires_typed_complete_acceptance() {
  const char *good[] = {"{\"accepted\":true,\"duplicate\":false,\"id\":1}", "{\"accepted\":true,\"duplicate\":true,\"id\":42}"};
  for (const char *s : good) TEST_ASSERT_TRUE(validAcknowledgement(s, strlen(s)));
  const char *bad[] = {"{}", "{\"accepted\":true}", "{\"accepted\":false,\"duplicate\":false,\"id\":1}",
    "{\"accepted\":true,\"duplicate\":\"false\",\"id\":1}", "{\"accepted\":true,\"duplicate\":false,\"id\":0}",
    "{\"accepted\":true,\"duplicate\":false,\"id\":1.5}", "<html>failure</html>"};
  for (const char *s : bad) TEST_ASSERT_FALSE(validAcknowledgement(s, strlen(s)));
}
void test_ack_rejects_trailing_documents_garbage_and_embedded_nul() {
  const char *suffixes[] = {
    "{\"accepted\":true,\"duplicate\":false,\"id\":1}garbage",
    "{\"accepted\":true,\"duplicate\":false,\"id\":1}{}",
    "{\"accepted\":true,\"duplicate\":false,\"id\":1}\n{\"accepted\":false}",
    "{\"accepted\":true,\"duplicate\":false,\"id\":1}\v"};
  for (const auto value : suffixes) TEST_ASSERT_FALSE(validAcknowledgement(value, strlen(value)));
  const char nul[] = "{\"accepted\":true,\"duplicate\":false,\"id\":1}\0suffix";
  TEST_ASSERT_FALSE(validAcknowledgement(nul, sizeof(nul) - 1));
  const char *whitespace = " \t\r\n{\"accepted\":true,\"duplicate\":false,\"id\":1} \t\r\n";
  TEST_ASSERT_TRUE(validAcknowledgement(whitespace, strlen(whitespace)));
  const char *escaped = "{\"accepted\":true,\"duplicate\":false,\"id\":1,\"note\":\"}\\\"{\"}";
  TEST_ASSERT_TRUE(validAcknowledgement(escaped, strlen(escaped)));
}
void test_boot_probation_waits_beyond_watchdog_and_confirms_recent_progress() {
  BootHealth health{100, 45100, 45100, 45100, true};
  TEST_ASSERT_EQUAL(BootDecision::wait, evaluateBootHealth(10100, health));
  TEST_ASSERT_EQUAL(BootDecision::wait, evaluateBootHealth(45099, health));
  TEST_ASSERT_EQUAL(BootDecision::confirm, evaluateBootHealth(45100, health));
  // No Wi-Fi connectivity or DHT validity enters this local liveness decision.
  health.localReady = false;
  TEST_ASSERT_EQUAL(BootDecision::reject, evaluateBootHealth(45100, health));
}
void test_boot_probation_rejects_started_then_stalled_or_missing_task() {
  BootHealth health{100, 200, 200, 200, true};
  TEST_ASSERT_EQUAL(BootDecision::reject, evaluateBootHealth(45100, health));
  for (unsigned task = 0; task < 3; ++task) {
    health = {100, 45100, 45100, 45100, true};
    uint64_t *progress[] = {&health.acquisitionProgressMs, &health.storageProgressMs, &health.networkProgressMs};
    *progress[task] = 200;
    TEST_ASSERT_EQUAL(BootDecision::reject, evaluateBootHealth(45100, health));
    *progress[task] = 0;
    TEST_ASSERT_EQUAL(BootDecision::reject, evaluateBootHealth(45100, health));
  }
}
void test_delivery_is_request_only_and_survives_uptime_wrap() {
  char immutable[] = "{\"bootId\":\"old-boot\",\"sequence\":1,\"sampledUptimeMs\":123}";
  char body[256]; TEST_ASSERT_TRUE(addDeliveryContext(immutable, "new-boot", 4294968000ULL, body, sizeof(body)));
  TEST_ASSERT_NULL(strstr(immutable, "delivery"));
  StaticJsonDocument<512> doc; TEST_ASSERT_FALSE(bool(deserializeJson(doc, body)));
  TEST_ASSERT_EQUAL_STRING("old-boot", doc["bootId"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("new-boot", doc["delivery"]["bootId"].as<const char *>());
  TEST_ASSERT_EQUAL_UINT64(4294968000ULL, doc["delivery"]["uptimeMs"].as<uint64_t>());
  TEST_ASSERT_FALSE(addDeliveryContext(immutable, "new-boot", 1, body, 16));
}
void test_config_json_rejects_coercion_missing_and_fractional_fields() {
  const char *json = "{\"version\":2,\"sampleIntervalMs\":2000,\"temperatureLow\":18,\"temperatureHigh\":30,\"humidityLow\":30,\"humidityHigh\":70,\"humidityAlertsEnabled\":false,\"temperatureOffset\":0,\"humidityOffset\":0,\"emaAlpha\":0.35,\"hysteresisC\":1,\"debounceSamples\":2}";
  StaticJsonDocument<1024> doc; deserializeJson(doc, json); DeviceConfig c;
  TEST_ASSERT_TRUE(parseDeviceConfig(doc.as<JsonVariantConst>(), c));
  doc["sampleIntervalMs"] = "2000"; TEST_ASSERT_FALSE(parseDeviceConfig(doc.as<JsonVariantConst>(), c));
  doc["sampleIntervalMs"] = 2000.5; TEST_ASSERT_FALSE(parseDeviceConfig(doc.as<JsonVariantConst>(), c));
  doc["sampleIntervalMs"] = 2000; doc["humidityAlertsEnabled"] = 0; TEST_ASSERT_FALSE(parseDeviceConfig(doc.as<JsonVariantConst>(), c));
  doc["humidityAlertsEnabled"] = false; doc.remove("temperatureLow"); TEST_ASSERT_FALSE(parseDeviceConfig(doc.as<JsonVariantConst>(), c));
}
