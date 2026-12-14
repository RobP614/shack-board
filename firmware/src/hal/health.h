#pragma once
// Adapted from the Bills Board health.*: reset-reason logging and crash counting in RTC memory with the safe-mode
// decision (portable logic: core/crash_guard.*). Bills' soak statistics (relay poll counters) are left out until
// the Phase 2 feed task exists; the loop-gap and heap figures are kept.
#include <stddef.h>
#include <stdint.h>

#include "core/crash_guard.h"
#include "core/self_heal.h"

void healthBegin();              // first thing in setup(): classify this boot's reset and update the RTC record
void healthLogBoot();            // after the banner: reset reason, brownout warning, safe-mode notice
bool healthSafeMode();           // true while the crash fallback is active
ResetReason healthResetReason(); // this boot's reset reason (healthBegin)
void healthLoop(uint32_t nowMs); // every loop: loop-gap tracking, 1 s crash-guard tick
void healthPrintSummary();       // serial `S`
uint32_t healthUptimeS();
// Self-heal (core/self_heal.h): call every loop (samples once a second). A reason other than None means "restart now":
// it is already recorded in RTC memory (hourly limit, boot log); the caller saves what it must and calls ESP.restart().
HealReason healthSelfHealCheck(uint32_t nowMs, bool wifiUp, bool relayFailing, bool busy);
void healthDescribeSelfHeal(char *out, size_t n);
uint32_t healthSelfHealRestarts();   // since power-on
bool healthBootAfterSelfHeal();      // this boot followed a self-heal restart (no power-on greeting: quiet recovery)
