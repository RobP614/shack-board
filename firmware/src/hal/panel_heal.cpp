#include "panel_heal.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "display.h"
#include "ota.h"
#include "watchdog.h"

static PanelHeal heal;
static char healthWhy[96] = "not checked yet";   // the latest check: "ok" or the reason
static char lastFailWhy[96] = "";                // the latest failed check's reason
static const char *lastResult = "";              // panelResultName() of the latest restart
static const char *bootTest = "";
static bool restartedOnce = false;

static void printRestart(const char *what, const PanelRestartResult &r) {
  Serial.printf("panel: %s #%u: %s, dark %u us, with redraw %u us\n", what, (unsigned)displayRestartStats().restarts,
                r.ok && !r.rebuilt ? "in place (low memory)" : panelResultName(r), (unsigned)r.darkUs,
                (unsigned)r.totalUs);
}

static PanelRestartResult restart(PanelRestartKind k, uint32_t nowMs) {
  const PanelRestartResult r = displayRestart(k);
  heal.restarted(k, nowMs);
  lastResult = panelResultName(r);
  restartedOnce = true;
  return r;
}

static bool check(uint32_t nowMs) {
  const bool ok = displayHealthy(healthWhy, sizeof healthWhy);
  if (ok) snprintf(healthWhy, sizeof healthWhy, "ok");
  else snprintf(lastFailWhy, sizeof lastFailWhy, "%s", healthWhy);
  if (heal.noteHealth(ok, nowMs)) Serial.printf("panel health: FAIL: %s\n", healthWhy);
  return ok;
}

void panelHealBegin(bool safeMode) {
  const uint32_t now = millis();
  heal.begin(now);
  if (safeMode) {
    bootTest = "skipped";
    Serial.println("panel: safe mode, boot test restart skipped (automatic restarts are off in safe mode)");
  } else if (!displayReady()) {
    bootTest = "skipped";
  } else {
    const PanelRestartResult r = restart(PanelRestartKind::Manual, millis());
    bootTest = panelResultName(r);
    printRestart("boot test restart", r);
  }
  heal.healthCheckDue(millis());   // the first periodic check is a full interval from here
  if (check(millis())) Serial.println("panel health: ok");
}

bool panelHealLoop(uint32_t nowMs, const PanelHealBlocks &blocks) {
  if (heal.healthCheckDue(nowMs)) check(nowMs);
  const PanelRestartKind k = heal.due(nowMs, blocks);
  if (k == PanelRestartKind::None) return false;
  if (k == PanelRestartKind::Health)
    Serial.printf("panel health: %d failed checks in a row, restarting the display\n", heal.consecutiveBad());
  const PanelRestartResult r = restart(k, millis());
  if (k == PanelRestartKind::Health) printRestart("health restart", r);
  else if (!r.ok || !r.rebuilt) printRestart("timer restart", r);   // the normal case stays quiet (counted)
  return true;
}

void panelHealRestartNow() {
  if (otaUpdating(nullptr)) {
    Serial.println("panel: an OTA update is running; restart refused");
    return;
  }
  printRestart("restart", restart(PanelRestartKind::Manual, millis()));
}

void panelHealPrintHealth() {
  if (check(millis())) Serial.println("panel health: ok");
  else Serial.printf("panel health: FAIL: %s\n", healthWhy);
}

// n full restarts back to back. Each frees and re-allocates the panel's frame buffers, DMA descriptors and GDMA
// channel, so a leak shows as a falling free heap (other tasks, e.g. a relay poll, can move it by a few hundred
// bytes either way). The DMA-capable figure is where the frame buffers live. 500 x ~20 ms stays well inside the
// task watchdog, which is fed every iteration anyway.
void panelHealStress(const char *arg) {
  if (otaUpdating(nullptr)) {
    Serial.println("panel: an OTA update is running; stress refused");
    return;
  }
  int n = PANEL_STRESS_DEFAULT;
  if (*arg) {
    char *end = nullptr;
    const long v = strtol(arg, &end, 10);
    if (!end || *end || v < 1) {
      Serial.printf("usage: I <n>   (1..%d)\n", PANEL_STRESS_MAX);
      return;
    }
    n = v > PANEL_STRESS_MAX ? PANEL_STRESS_MAX : (int)v;
  }
  const uint32_t heap0 = ESP.getFreeHeap();
  const uint32_t dma0 = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  const uint32_t blk0 = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  Serial.printf("panel stress: %d restarts; before: heap %u, DMA heap %u (largest block %u)\n", n, (unsigned)heap0,
                (unsigned)dma0, (unsigned)blk0);
  Serial.flush();
  const uint32_t t0 = millis();
  uint32_t maxDark = 0, maxTotal = 0;
  int rebuilt = 0, failed = 0;
  for (int i = 0; i < n; i++) {
    wdtFeed();
    const PanelRestartResult r = restart(PanelRestartKind::Manual, millis());
    if (r.darkUs > maxDark) maxDark = r.darkUs;
    if (r.totalUs > maxTotal) maxTotal = r.totalUs;
    rebuilt += r.rebuilt;
    failed += !r.ok;
  }
  const uint32_t ms = millis() - t0;
  const uint32_t heap1 = ESP.getFreeHeap();
  const uint32_t dma1 = heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  const uint32_t blk1 = heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  Serial.printf("panel stress: done in %u ms (%d rebuilt, %d in place, %d failed); max dark %u us, max with redraw "
                "%u us\n",
                (unsigned)ms, rebuilt, n - rebuilt - failed, failed, (unsigned)maxDark, (unsigned)maxTotal);
  Serial.printf("panel stress: after:  heap %u (%+d), DMA heap %u (%+d), largest block %u (%+d)\n", (unsigned)heap1,
                (int)(heap1 - heap0), (unsigned)dma1, (int)(dma1 - dma0), (unsigned)blk1, (int)(blk1 - blk0));
  panelHealPrintHealth();
}

void panelHealDescribe(char *out, size_t n) {
  const PanelRestartStats s = displayRestartStats();
  snprintf(out, n, "panel: %s, restarts %u (timer %u, health %u, manual %u; in place %u, failed %u), longest dark %u us, "
                   "health %s, checks %u failed %u%s%s",
           displayReady() ? "running" : "NONE", (unsigned)s.restarts, (unsigned)s.timer, (unsigned)s.health,
           (unsigned)s.manual, (unsigned)s.inPlace, (unsigned)s.failures, (unsigned)s.maxDarkUs, healthWhy,
           (unsigned)heal.checks(), (unsigned)heal.failedChecks(), *lastFailWhy ? ", last failure: " : "", lastFailWhy);
}

PanelStatus panelHealStatus(uint32_t nowMs) {
  const PanelRestartStats s = displayRestartStats();
  PanelStatus p;
  p.ok = displayReady();
  p.restarts = s.restarts;
  p.timerRestarts = s.timer;
  p.healthRestarts = s.health;
  p.manualRestarts = s.manual;
  p.inPlace = s.inPlace;
  p.failed = s.failures;
  p.lastResult = lastResult;
  p.lastDarkUs = s.lastDarkUs;
  p.maxDarkUs = s.maxDarkUs;
  if (restartedOnce) p.lastRestartAgoS = (uint32_t)(nowMs - heal.lastRestartMs()) / 1000;
  p.bootTest = bootTest;
  p.healthOk = heal.checks() > 0 && heal.lastCheckOk();
  p.health = healthWhy;
  p.healthChecks = heal.checks();
  p.healthFails = heal.failedChecks();
  p.lastFail = lastFailWhy;
  if (heal.everFailed()) p.lastFailAgoS = (uint32_t)(nowMs - heal.lastFailMs()) / 1000;
  return p;
}
