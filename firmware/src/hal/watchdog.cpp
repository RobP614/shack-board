#include "watchdog.h"

#include <Arduino.h>
#include <esp_task_wdt.h>

#include "config.h"
#include "core/block_guard.h"

static BlockGuard guard;
static int depth[BlockGuard::SLOTS];   // per slot, touched only by that slot's task

void wdtBegin() {
  // The Arduino core already runs the TWDT (5 s, panic, core 0 idle task): widen it to WDT_TIMEOUT_S.
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms = WDT_TIMEOUT_S * 1000;
  cfg.idle_core_mask = 1u << 0;   // the core the WiFi/poll/OTA tasks share; the loop task is subscribed itself
  cfg.trigger_panic = true;
  esp_err_t e = esp_task_wdt_reconfigure(&cfg);
  if (e == ESP_ERR_INVALID_STATE) e = esp_task_wdt_init(&cfg);   // not initialised by the core
  if (e != ESP_OK) Serial.printf("watchdog: configure failed (%s)\n", esp_err_to_name(e));
  wdtSubscribeSelf();
  Serial.printf("watchdog: %u s task watchdog on the loop and OTA tasks\n", (unsigned)WDT_TIMEOUT_S);
}

void wdtSubscribeSelf() {
  const esp_err_t e = esp_task_wdt_add(nullptr);
  if (e != ESP_OK && e != ESP_ERR_INVALID_ARG) Serial.printf("watchdog: subscribe failed (%s)\n", esp_err_to_name(e));
}

void wdtFeed() { esp_task_wdt_reset(); }

void wdtSupervise() {
  const int s = guard.overdue(millis(), WDT_BLOCKING_MAX_MS);
  if (s < 0) return;
  Serial.printf("watchdog: %s task blocked for more than %u s in a network/flash call: resetting\n",
                s == WDT_SLOT_POLL ? "poll" : (s == WDT_SLOT_OTA ? "OTA" : "?"), (unsigned)(WDT_BLOCKING_MAX_MS / 1000));
  Serial.flush();
  abort();   // panic reset: counted as a crash by the crash guard
}

WdtBlocking::WdtBlocking(int slot) : slot_(slot), active_(slot >= 0 && slot < BlockGuard::SLOTS) {
  if (!active_) return;
  if (depth[slot_]++ == 0) {
    guard.enter(slot_, millis());
    esp_task_wdt_delete(nullptr);
  }
}

void WdtBlocking::end() {
  if (!active_) return;
  active_ = false;
  if (--depth[slot_] == 0) {
    esp_task_wdt_add(nullptr);
    esp_task_wdt_reset();   // a re-subscribed task starts with a fresh deadline
    guard.leave(slot_);
  }
}
