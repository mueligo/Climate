#include "reliability.h"
#include <string.h>
#include <math.h>
#include <limits.h>

namespace reliability {
uint32_t checksum(const void *data, size_t size) {
  uint32_t crc = 0xffffffffU;
  const auto *bytes = static_cast<const uint8_t *>(data);
  while (size--) {
    crc ^= *bytes++;
    for (unsigned i = 0; i < 8; ++i)
      crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}
bool validRecord(const Record &r) {
  return r.magic == kRecordMagic && r.ordinal > 0 && r.length > 0 &&
    r.length < kPayloadSize && r.payload[r.length] == '\0' &&
    r.crc == checksum(&r, offsetof(Record, crc));
}
bool validCheckpoint(const Checkpoint &c) {
  return c.magic == kRecordMagic && c.crc == checksum(&c, offsetof(Checkpoint, crc));
}
DurableQueue::DurableQueue(Storage &storage) : storage_(storage) {}
bool DurableQueue::recover() {
  memset(ordinals_, 0, sizeof(ordinals_));
  acknowledged_ = durableAck_ = 0;
  pendingAcks_ = 0;
  unreadable_ = false;
  Checkpoint c{};
  for (size_t i = 0; i < 2; ++i) {
    if (storage_.readCheckpoint(i, c)) {
      if (validCheckpoint(c)) {
        if (c.acknowledged >= durableAck_) { durableAck_ = c.acknowledged; checkpointSlot_ = i; }
      } else ++corrupt;
    }
  }
  acknowledged_ = durableAck_;
  uint64_t highest = durableAck_;
  Record r{};
  for (size_t i = 0; i < kCapacity; ++i) {
    if (!storage_.readRecord(i, r)) continue; // absent/unwritten slots
    if (!validRecord(r) || r.ordinal % kCapacity != i) { ++corrupt; continue; }
    ordinals_[i] = r.ordinal;
    if (r.ordinal > highest) highest = r.ordinal;
  }
  next_ = highest + 1;
  writable_ = next_ != 0;
  return writable_;
}
size_t DurableQueue::depth() const {
  size_t count = 0;
  for (auto ordinal : ordinals_) if (ordinal > acknowledged_) ++count;
  return count;
}
bool DurableQueue::append(const char *payload, size_t length) {
  if (!writable_ || !payload || length == 0 || length >= kPayloadSize) { ++dropped; return false; }
  const size_t slot = next_ % kCapacity;
  // Reclamation is forbidden until the ACK is durable. Flush a partial batch
  // only when necessary; server idempotence covers replays after a power cut.
  if (ordinals_[slot] > durableAck_ && ordinals_[slot] <= acknowledged_ && !checkpoint()) {
    ++dropped; return false;
  }
  if (ordinals_[slot] > durableAck_) { ++dropped; return false; }
  Record r;
  memset(&r, 0, sizeof(r));
  r.magic = kRecordMagic; r.length = length; r.ordinal = next_;
  memcpy(r.payload, payload, length);
  r.crc = checksum(&r, offsetof(Record, crc));
  Record verify{};
  if (!storage_.writeRecord(slot, r) || !storage_.readRecord(slot, verify) ||
      !validRecord(verify) || memcmp(&r, &verify, sizeof(r)) != 0) {
    ++writeFailures; ++dropped;
    // A failed write can have reached flash. Stop writes until reboot/recovery;
    // never reuse this ordinal for a different immutable payload.
    writable_ = false;
    return false;
  }
  ordinals_[slot] = next_++;
  if (!next_) writable_ = false;
  return true;
}
bool DurableQueue::peek(Record &r) {
  if (unreadable_) return false;
  uint64_t oldest = UINT64_MAX; size_t slot = kCapacity;
  for (size_t i = 0; i < kCapacity; ++i)
    if (ordinals_[i] > acknowledged_ && ordinals_[i] < oldest) { oldest = ordinals_[i]; slot = i; }
  if (slot == kCapacity) return false;
  if (!storage_.readRecord(slot, r) || !validRecord(r) || r.ordinal != oldest) {
    ++corrupt; writable_ = false; unreadable_ = true; return false; // retain poison; explicit maintenance required
  }
  return true;
}
bool DurableQueue::acknowledge(uint64_t ordinal) {
  Record current{};
  if (!peek(current) || current.ordinal != ordinal) return false;
  acknowledged_ = ordinal;
  if (++pendingAcks_ >= 8) return checkpoint();
  return true;
}
bool DurableQueue::checkpoint() {
  if (acknowledged_ == durableAck_) return true;
  Checkpoint c{}; c.acknowledged = acknowledged_; c.magic = kRecordMagic;
  c.crc = checksum(&c, offsetof(Checkpoint, crc));
  const size_t slot = 1 - checkpointSlot_;
  Checkpoint verify{};
  if (!storage_.writeCheckpoint(slot, c) || !storage_.readCheckpoint(slot, verify) ||
      !validCheckpoint(verify) || verify.acknowledged != acknowledged_) { ++writeFailures; return false; }
  durableAck_ = acknowledged_; checkpointSlot_ = slot; pendingAcks_ = 0;
  return true;
}
bool validConfig(const DeviceConfig &c) {
  return c.version >= 1 && c.sampleIntervalMs >= 2000 && c.sampleIntervalMs <= 3600000 &&
    isfinite(c.temperatureLow) && isfinite(c.temperatureHigh) && c.temperatureLow >= -40 && c.temperatureHigh <= 80 && c.temperatureLow < c.temperatureHigh &&
    isfinite(c.humidityLow) && isfinite(c.humidityHigh) && c.humidityLow >= 0 && c.humidityHigh <= 100 && c.humidityLow < c.humidityHigh &&
    isfinite(c.temperatureOffset) && fabsf(c.temperatureOffset) <= 10 && isfinite(c.humidityOffset) && fabsf(c.humidityOffset) <= 20 &&
    isfinite(c.emaAlpha) && c.emaAlpha >= .05F && c.emaAlpha <= 1 && isfinite(c.hysteresisC) && c.hysteresisC >= 0 && c.hysteresisC <= 10 &&
    c.hysteresisC < c.temperatureHigh - c.temperatureLow && c.debounceSamples >= 1 && c.debounceSamples <= 10;
}
bool validDeviceId(const char *id) {
  if (!id) return false;
  const size_t length = strlen(id);
  if (length < 1 || length > 64) return false;
  for (size_t i = 0; i < length; ++i) {
    char c = id[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
  }
  return true;
}
bool validUrl(const char *url, bool allowHttp) {
  if (!url || strlen(url) > 384) return false;
  const char *authority = nullptr;
  if (strncmp(url, "https://", 8) == 0) authority = url + 8;
  else if (allowHttp && strncmp(url, "http://", 7) == 0) authority = url + 7;
  else return false;
  if (!*authority || *authority == '/') return false;
  for (const char *p = authority; *p; ++p)
    if (static_cast<unsigned char>(*p) <= 32 || *p == '@' || *p == '#' || *p == '\\') return false;
  const char *end = authority;
  while (*end && *end != '/' && *end != '?') ++end;
  if (end == authority) return false;
  const char *port = nullptr;
  for (const char *p = authority; p < end; ++p) {
    const char c = *p;
    if (c == ':') { if (port || p == authority) return false; port = p + 1; }
    else if (port) { if (c < '0' || c > '9') return false; }
    else if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) return false;
  }
  if (port) {
    if (port == end || end - port > 5) return false;
    uint32_t number = 0; for (const char *p = port; p < end; ++p) number = number * 10 + (*p - '0');
    if (!number || number > 65535) return false;
  }
  return true;
}
uint32_t retryDelay(uint8_t failureCount, uint32_t entropy, bool permanent) {
  uint32_t base = permanent ? 300000 : (1000U << (failureCount > 8 ? 8 : failureCount));
  if (base > 300000) base = 300000;
  return base + entropy % (base / 4 + 1); // at most 375 s, never a tight loop
}
bool takeSequence(uint32_t &next, uint32_t &sequence) {
  if (next == UINT32_MAX) return false;
  sequence = next++;
  return true;
}
BootDecision evaluateBootHealth(uint64_t now, const BootHealth &health) {
  if (now < health.startedAtMs || now - health.startedAtMs < kBootProbationMs) return BootDecision::wait;
  if (!health.localReady) return BootDecision::reject;
  const uint64_t progress[] = {health.acquisitionProgressMs, health.storageProgressMs, health.networkProgressMs};
  for (const uint64_t tick : progress)
    if (!tick || tick < health.startedAtMs || tick > now || now - tick > kBootProgressFreshMs) return BootDecision::reject;
  return BootDecision::confirm;
}
} // namespace reliability
