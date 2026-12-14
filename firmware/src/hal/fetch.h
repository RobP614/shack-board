#pragma once
// Relay feeds on the ESP32 (ARCHITECTURE section 8): one FreeRTOS task on core 0 polls the enabled feeds one at a
// time over HTTPS (core CA bundle, never insecure) from SB_RELAY_BASE, each GET under the 75 s block guard. The poll
// schedule, parsing and backoff are core/feeds (FeedRunner); this file only moves bytes.
//
// app.data / app.feeds / app.settings are shared with the loop task: both sides hold dataLock() while they touch
// them (the loop around app.tick() and the web server, this task around FeedRunner::due() / complete()).
#include <stddef.h>

#include "core/app.h"

void fetchBegin(App *app);       // after settings are loaded and WiFi is started
void dataLock();
void dataUnlock();
bool fetchRelayPollGood();       // the most recent relay poll succeeded (OTA: download only after a good poll)
bool fetchRelayFailing();        // at least one relay poll was made and the most recent one failed (self-heal)
void fetchDescribe(char *out, size_t n);   // one line for the serial status

// RAII helper for dataLock / dataUnlock.
struct DataLock {
  DataLock() { dataLock(); }
  ~DataLock() { dataUnlock(); }
  DataLock(const DataLock &) = delete;
  DataLock &operator=(const DataLock &) = delete;
};
