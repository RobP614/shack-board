#pragma once
// Adapted from the Bills Board health.*: reset-reason logging and crash counting in RTC memory with the safe-mode
// decision (portable logic: core/crash_guard.*). Bills' soak statistics (relay poll counters) are left out until
// the Phase 2 feed task exists; the loop-gap and heap figures are kept.
#include <stdint.h>

void healthBegin();              // first thing in setup(): classify this boot's reset and update the RTC record
void healthLogBoot();            // after the banner: reset reason, brownout warning, safe-mode notice
bool healthSafeMode();           // true while the crash fallback is active
void healthLoop(uint32_t nowMs); // every loop: loop-gap tracking, 1 s crash-guard tick
void healthPrintSummary();       // serial `S`
uint32_t healthUptimeS();
