#ifdef DEEP_SLEEP_MODE
#include "deep_sleep.h"
#include "reliability.h"
#include <esp_sleep.h>
#include <esp_system.h>
#include <Arduino.h>

// CRC32 (same poly as reliability.cpp) over the non-crc fields.
static uint32_t crc32(const void *data, size_t size) {
  uint32_t crc = 0xffffffffU;
  const auto *b = static_cast<const uint8_t *>(data);
  while (size--) { crc ^= *b++; for (unsigned i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U))); }
  return ~crc;
}

static constexpr uint32_t kMagic = 0xD5300001U;

// RTC memory — survives deep-sleep resets, cleared on power-on.
static RTC_DATA_ATTR SleepState rtcState;

bool sleepStateValid() {
  if (rtcState.magic != kMagic) return false;
  const uint32_t computed = crc32(&rtcState, offsetof(SleepState, crc));
  return computed == rtcState.crc;
}

SleepState loadSleepState() { return rtcState; }

void saveSleepState(const SleepState &s) {
  rtcState = s;
  rtcState.magic = kMagic;
  rtcState.crc = crc32(&rtcState, offsetof(SleepState, crc));
}

void enterDeepSleep(uint64_t sleepUs) {
  Serial.printf("[SLEEP] entering deep sleep for %.1f s\n", sleepUs / 1e6f);
  Serial.flush();
  // Cap at ESP32 hardware limit (~71 minutes).
  constexpr uint64_t kMaxUs = 4294967295ULL;
  esp_sleep_enable_timer_wakeup(sleepUs > kMaxUs ? kMaxUs : sleepUs);
  esp_deep_sleep_start();
}

bool wakeFromDeepSleep() {
  return esp_reset_reason() == ESP_RST_DEEPSLEEP &&
         esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
}
#endif // DEEP_SLEEP_MODE
