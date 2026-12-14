#pragma once
// Ported from the Bills Board. Crash fallback logic, portable and injectable: no Arduino/ESP headers, no clock reads.
//
// The firmware keeps a CrashRecord in RTC_NOINIT memory (survives a reset, not a power loss). At boot the reset
// reason is classified; abnormal resets (panic, watchdogs, brownout) are timestamped on an "accumulated uptime"
// axis (seconds of running time across resets, since millis() restarts at every boot). CRASH_LIMIT abnormal resets
// within CRASH_WINDOW_S = safe mode; it ends after SAFE_EXIT_S of uptime without another abnormal reset.
// A power-on / reset-button reset, or a different firmware version, starts over.
#include <stddef.h>
#include <stdint.h>

#include "config.h"

enum class ResetReason : uint8_t {
  Unknown, PowerOn, External, Software, Panic, IntWdt, TaskWdt, Wdt, DeepSleep, Brownout, Other
};
const char *resetReasonName(ResetReason r);
bool resetIsAbnormal(ResetReason r);        // Panic, IntWdt, TaskWdt, Wdt, Brownout
bool resetClearsHistory(ResetReason r);     // PowerOn, External: a person or the power supply started it

struct CrashRecord {
  uint32_t magic;
  uint32_t fwHash;                 // firmware version the history belongs to
  uint32_t accumS;                 // accumulated uptime (s) before this boot
  uint32_t aliveS;                 // uptime (s) of this boot so far (crashGuardTick)
  uint32_t crashS[CRASH_LIMIT];    // accumS-axis times of the latest abnormal resets, oldest first
  uint8_t nCrash;
  uint8_t safe;                    // 1 = safe mode active
  uint8_t lastReason;              // ResetReason of the last boot
  uint8_t healPending;             // HealReason of a self-heal restart just requested (core/self_heal.h), 0 = none
  uint32_t safeEntries;            // times safe mode was entered since power-on
  uint32_t abnormalTotal;          // abnormal resets since power-on
  uint32_t healAtS[2];             // accumS-axis time of the last self-heal restart per reason (relay, memory), 0 = never
  uint32_t healTotal;              // self-heal restarts since power-on (software resets: never counted as crashes)
  uint32_t check;                  // checksum of everything above
};

struct CrashBootResult {
  bool safe = false;
  bool enteredNow = false;         // safe mode started at this boot
  bool abnormal = false;           // this boot followed an abnormal reset
  bool brownout = false;
  bool recordReset = false;        // history discarded (power-on, new firmware, or corrupt memory)
  int recentCrashes = 0;           // abnormal resets inside the window, including this one
};

uint32_t crashFwHash(const char *version);
bool crashRecordValid(const CrashRecord &r);
// Call once per boot with the reason for THIS boot. Validates (and if needed re-initialises) the record.
CrashBootResult crashGuardBoot(CrashRecord &r, ResetReason reason, uint32_t fwHash);
// Call about once a second with this boot's uptime in seconds. Returns true the moment safe mode ends.
bool crashGuardTick(CrashRecord &r, uint32_t uptimeS);
// Seconds of safe mode left (0 if not in safe mode) at this boot's uptime.
uint32_t crashSafeRemainingS(const CrashRecord &r, uint32_t uptimeS);

// Self-heal restarts (core/self_heal.h). `reason` 1 = relay stuck, 2 = low memory (HealReason values). The record
// keeps when each last happened on the accumulated-uptime axis, so the hourly limit holds across the restart itself.
// Note just before ESP.restart(): stamps the time, counts it and sets healPending (read once at the next boot).
void crashNoteHealRestart(CrashRecord &r, uint8_t reason, uint32_t uptimeS);
// Seconds since the last self-heal restart for `reason` (UINT32_MAX = never, or not since power-on / new firmware).
uint32_t crashSinceHealS(const CrashRecord &r, uint8_t reason, uint32_t uptimeS);
// The self-heal reason of the restart that started this boot (0 = none), cleared on read.
uint8_t crashTakeHealPending(CrashRecord &r);
