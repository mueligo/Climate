#pragma once
// Deep-sleep mode for battery-powered operation.
// Compile with -DDEEP_SLEEP_MODE=1 to activate.
// Always-on (default) mode is completely unaffected.

#ifdef DEEP_SLEEP_MODE

#include <stdint.h>
#include "reliability.h"

// RTC_DATA_ATTR persists across deep-sleep cycles (survives reset, not power loss).
// We keep the EMA state so smoothing carries over across wakes.
struct SleepState {
  uint32_t magic;           // 0xD5300001 = valid
  uint64_t ordinal;         // last queue ordinal (for boot-id continuity)
  uint32_t sequence;        // monotone reading sequence
  float    emaTemp;         // last EMA temperature value
  float    emaHumidity;     // last EMA humidity value
  uint32_t sensorFailures;  // accumulated failures
  uint32_t dropped;         // accumulated drops
  uint32_t configVersion;   // known config version (detect server-side change)
  uint32_t crc;             // CRC32 of above fields
};

// Returns true if a valid SleepState was found in RTC memory.
bool sleepStateValid();

// Load / save the RTC-persisted state.
SleepState loadSleepState();
void       saveSleepState(const SleepState &s);

// Schedule next wake and enter deep sleep.
// sleepUs: microseconds to sleep (capped at ~68 minutes by hardware).
void enterDeepSleep(uint64_t sleepUs);

// Was the previous reset a timer wake-up from deep sleep?
bool wakeFromDeepSleep();

#endif // DEEP_SLEEP_MODE
