#include "health.h"

#include <Arduino.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "config.h"
#include "core/crash_guard.h"
#include "memory.h"

// RTC_NOINIT: kept across any reset except a power loss (then the checksum fails and the record starts over).
static RTC_NOINIT_ATTR CrashRecord rec;
static CrashBootResult boot;
static ResetReason reason = ResetReason::Unknown;
static uint32_t lastTickMs = 0, lastLoopMs = 0, maxGapMs = 0;
static uint32_t lastMemLogMs = 0;
static const uint32_t MEM_LOG_EVERY_MS = 10UL * 60 * 1000;   // one heap line every 10 min (soak tests)
static SelfHeal heal;
static uint32_t lastHealMs = 0;
static bool relayHeldLogged = false, memHeldLogged = false;
static HealReason previousHeal = HealReason::None;   // the self-heal restart that started this boot

static ResetReason mapReason(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return ResetReason::PowerOn;
    case ESP_RST_EXT:
    case ESP_RST_USB:
    case ESP_RST_JTAG: return ResetReason::External;   // a person or the flashing tool
    case ESP_RST_SW: return ResetReason::Software;
    case ESP_RST_PANIC: return ResetReason::Panic;
    case ESP_RST_INT_WDT: return ResetReason::IntWdt;
    case ESP_RST_TASK_WDT: return ResetReason::TaskWdt;
    case ESP_RST_WDT: return ResetReason::Wdt;
    case ESP_RST_DEEPSLEEP: return ResetReason::DeepSleep;
    case ESP_RST_BROWNOUT: return ResetReason::Brownout;
    case ESP_RST_UNKNOWN: return ResetReason::Unknown;
    default: return ResetReason::Other;
  }
}

uint32_t healthUptimeS() { return (uint32_t)(esp_timer_get_time() / 1000000); }   // 64-bit clock: no 49-day wrap

ResetReason healthResetReason() { return reason; }

void healthBegin() {
  reason = mapReason(esp_reset_reason());
  boot = crashGuardBoot(rec, reason, crashFwHash(FW_VERSION));
  previousHeal = reason == ResetReason::Software ? (HealReason)crashTakeHealPending(rec) : HealReason::None;
  if (reason != ResetReason::Software) crashTakeHealPending(rec);   // a crash / power-on in between: stale
}

void healthLogBoot() {
  Serial.printf("reset reason: %s%s\n", resetReasonName(reason), boot.abnormal ? " (abnormal)" : "");
  if (previousHeal != HealReason::None)
    Serial.printf("previous restart: self-heal (%s), not counted as a crash; %u self-heal restart(s) since power-on\n",
                  healReasonName(previousHeal), (unsigned)rec.healTotal);
  if (boot.brownout) Serial.println("BROWNOUT - power supply or brightness too high");
  if (boot.recordReset) Serial.println("crash history: started fresh (power-on, reset button, new firmware or lost memory)");
  else Serial.printf("crash history: %d abnormal reset(s) in the last %u min, %u since power-on\n", boot.recentCrashes,
                     (unsigned)(CRASH_WINDOW_S / 60), (unsigned)rec.abnormalTotal);
  if (rec.safe) {
    Serial.printf("SAFE MODE: %d abnormal resets within %u min. Showing the safe-mode screen; WiFi, the setup page and "
                  "OTA keep running. Back to normal after %u min without a crash (%u min left)\n",
                  boot.recentCrashes >= CRASH_LIMIT ? boot.recentCrashes : CRASH_LIMIT, (unsigned)(CRASH_WINDOW_S / 60),
                  (unsigned)(SAFE_EXIT_S / 60), (unsigned)((crashSafeRemainingS(rec, 0) + 59) / 60));
  }
}

bool healthSafeMode() { return rec.safe != 0; }

void healthLoop(uint32_t nowMs) {
  if (lastLoopMs && nowMs - lastLoopMs > maxGapMs) maxGapMs = nowMs - lastLoopMs;
  lastLoopMs = nowMs;
  if (nowMs - lastTickMs >= 1000) {
    lastTickMs = nowMs;
    if (crashGuardTick(rec, healthUptimeS()))
      Serial.printf("safe mode: %u min without a crash, resuming the normal display\n", (unsigned)(SAFE_EXIT_S / 60));
  }
  if (nowMs - lastMemLogMs >= MEM_LOG_EVERY_MS) {
    lastMemLogMs = nowMs;
    char buf[200];
    memDescribe(buf, sizeof buf);
    Serial.printf("%s (up %u s)\n", buf, (unsigned)healthUptimeS());
  }
}

HealReason healthSelfHealCheck(uint32_t nowMs, bool wifiUp, bool relayFailing, bool busy) {
  if (lastHealMs && nowMs - lastHealMs < 1000) return HealReason::None;
  lastHealMs = nowMs ? nowMs : 1;
  const uint32_t up = healthUptimeS();
  HealInputs in;
  in.nowMs = nowMs;
  in.wifiUp = wifiUp;
  in.relayFailing = relayFailing;
  in.busy = busy;
  in.largestInternal = memStats().internalLargest;
  in.sinceRelayHealS = crashSinceHealS(rec, (uint8_t)HealReason::RelayStuck, up);
  in.sinceMemHealS = crashSinceHealS(rec, (uint8_t)HealReason::LowMemory, up);
  const HealReason r = heal.update(in);
  if (heal.relayHeld() && !relayHeldLogged)
    Serial.printf("self-heal: relay polls failing for %u min, but the last such restart was %u min ago; next try "
                  "once an hour has passed (the relay itself may be down)\n",
                  (unsigned)(heal.relayStuckForMs(nowMs) / 60000), (unsigned)(in.sinceRelayHealS / 60));
  relayHeldLogged = heal.relayHeld();
  if (heal.memHeld() && !memHeldLogged)
    Serial.printf("self-heal: largest internal block %u bytes for %u min, but the last such restart was %u min ago\n",
                  (unsigned)in.largestInternal, (unsigned)(heal.lowMemForMs(nowMs) / 60000),
                  (unsigned)(in.sinceMemHealS / 60));
  memHeldLogged = heal.memHeld();
  if (r != HealReason::None) crashNoteHealRestart(rec, (uint8_t)r, up);   // before ESP.restart(): survives it
  return r;
}

void healthDescribeSelfHeal(char *out, size_t n) {
  const uint32_t now = millis();
  snprintf(out, n, "self-heal: restarts since power-on %u, this boot after one: %s, relay failing for %u s, internal "
                   "block < %u KB for %u s",
           (unsigned)rec.healTotal, previousHeal != HealReason::None ? healReasonName(previousHeal) : "no",
           (unsigned)(heal.relayStuckForMs(now) / 1000), (unsigned)(HEAL_LOW_BLOCK_BYTES / 1024),
           (unsigned)(heal.lowMemForMs(now) / 1000));
}

uint32_t healthSelfHealRestarts() { return rec.healTotal; }
bool healthBootAfterSelfHeal() { return previousHeal != HealReason::None; }

void healthPrintSummary() {
  Serial.printf("health: up %us, reset %s, heap free %u (min %u), largest loop gap %u ms, abnormal resets %u, "
                "safe-mode entries %u, safe mode %s\n",
                (unsigned)healthUptimeS(), resetReasonName(reason), (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getMinFreeHeap(), (unsigned)maxGapMs, (unsigned)rec.abnormalTotal,
                (unsigned)rec.safeEntries, rec.safe ? "ON" : "off");
  char buf[220];
  memDescribe(buf, sizeof buf);
  Serial.println(buf);
  healthDescribeSelfHeal(buf, sizeof buf);
  Serial.println(buf);
  if (rec.safe) Serial.printf("safe mode ends in about %u min (if no further crash)\n",
                              (unsigned)((crashSafeRemainingS(rec, healthUptimeS()) + 59) / 60));
}
