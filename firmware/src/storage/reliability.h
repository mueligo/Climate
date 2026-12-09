#pragma once
#include <stdint.h>
#include <stddef.h>

namespace reliability {
constexpr size_t kCapacity = 256;
constexpr size_t kPayloadSize = 1536;
constexpr uint32_t kRecordMagic = 0x54545232;
struct Record {
  uint32_t magic;
  uint32_t length;
  uint64_t ordinal;
  char payload[kPayloadSize];
  uint32_t crc;
};
struct Checkpoint { uint64_t acknowledged; uint32_t magic; uint32_t crc; };
uint32_t checksum(const void *data, size_t size);
bool validRecord(const Record &record);
bool validCheckpoint(const Checkpoint &checkpoint);

// Writes must be flushed to stable storage before returning true. The queue also
// verifies readback. A single task must own this interface and DurableQueue.
class Storage {
public:
  virtual ~Storage() = default;
  virtual bool readRecord(size_t slot, Record &record) = 0;
  virtual bool writeRecord(size_t slot, const Record &record) = 0;
  virtual bool readCheckpoint(size_t slot, Checkpoint &checkpoint) = 0;
  virtual bool writeCheckpoint(size_t slot, const Checkpoint &checkpoint) = 0;
};
class DurableQueue {
public:
  explicit DurableQueue(Storage &storage);
  bool recover();
  bool append(const char *payload, size_t length);
  bool peek(Record &record);
  bool acknowledge(uint64_t ordinal);
  bool checkpoint();
  size_t depth() const;
  bool writable() const { return writable_; }
  uint32_t dropped = 0, corrupt = 0, writeFailures = 0;
private:
  Storage &storage_;
  uint64_t ordinals_[kCapacity] = {};
  uint64_t acknowledged_ = 0, durableAck_ = 0, next_ = 1;
  size_t checkpointSlot_ = 0;
  uint8_t pendingAcks_ = 0;
  bool writable_ = false;
  bool unreadable_ = false;
};

struct DeviceConfig {
  uint32_t version = 1, sampleIntervalMs = 10000;
  float temperatureLow = 18, temperatureHigh = 30;
  float humidityLow = 30, humidityHigh = 70;
  bool humidityAlertsEnabled = false;
  float temperatureOffset = 0, humidityOffset = 0, emaAlpha = .35F;
  float hysteresisC = 1;
  uint8_t debounceSamples = 2;
};
bool validConfig(const DeviceConfig &config);
bool validDeviceId(const char *id);
bool validUrl(const char *url, bool allowHttp);
uint32_t retryDelay(uint8_t failureCount, uint32_t entropy, bool permanent);
// Returns false at exhaustion; callers start a newly persisted boot epoch.
bool takeSequence(uint32_t &next, uint32_t &sequence);

constexpr uint64_t kBootProbationMs = 45000; // greater than the 30-second task watchdog
constexpr uint64_t kBootProgressFreshMs = 1000;
enum class BootDecision { wait, confirm, reject };
struct BootHealth {
  uint64_t startedAtMs, acquisitionProgressMs, storageProgressMs, networkProgressMs;
  bool localReady;
};
BootDecision evaluateBootHealth(uint64_t now, const BootHealth &health);
} // namespace reliability
