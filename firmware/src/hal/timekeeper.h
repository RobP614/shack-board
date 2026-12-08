#pragma once
// Wall clock (ARCHITECTURE section 6): at boot the RTC (if its time is valid) sets the system clock; NTP
// (pool.ntp.org, time.nist.gov) takes over once WiFi is up and writes the RTC after each sync.
#include "core/screens/registry.h"

void timeBegin();        // setup(): I2C + RTC probe, read
void timeStartNtp();     // first WiFi connection
void timeLoop();         // every loop: write the RTC after an NTP sync
Clock timeNow();         // epoch + source (none / rtc / ntp)
void timeDescribe(char *out, int n);
