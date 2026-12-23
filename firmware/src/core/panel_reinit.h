#pragma once
// Panel self-heal scheduling, ported from the Bills Board model/panel_reinit.*. Portable: the caller passes the time
// and the blocking states; hal/display.cpp does the hardware work and hal/panel_heal.cpp drives it from the loop.
//
// The panel has gone fully dark while the controller kept running (WiFi, polls and frame drawing normal; Bills Board
// twice on 2026-12-22, this board early on 2026-12-22 without a reset). The cause is not proven: the FM6126A driver
// chips losing their configuration registers, or the LCD_CAM / GDMA output path. Two triggers restart the display:
//   Timer:  every PANEL_REINIT_MS (catches faults no register shows, e.g. the FM6126A output-enable bit).
//   Health: PANEL_HEALTH_FAILS failed register checks in a row, at most once per PANEL_HEALTH_MIN_GAP_MS.
// Never while an OTA download / flash write runs, and never in safe mode: if the restart path itself were what
// crashed, safe mode must leave the board running so a fixed build can still arrive over the air.
#include <stdint.h>

#include <string>

#include "config.h"

// Timer: true when at least `intervalMs` have passed since `lastMs` (the last restart of any kind, or boot), no
// animation is playing and no OTA download / flash write is in progress. A blocked restart is deferred, not skipped:
// it runs on the first call after the block clears. millis() wrap-safe. intervalMs 0 = off.
bool panelReinitDue(uint32_t nowMs, uint32_t lastMs, bool animating, bool otaBusy,
                    uint32_t intervalMs = PANEL_REINIT_MS);

// Health check: true when `consecutiveBad` failed checks in a row reached PANEL_HEALTH_FAILS, at least
// PANEL_HEALTH_MIN_GAP_MS have passed since the last health-triggered restart (`lastHealthRestartMs`; start it at
// now - PANEL_HEALTH_MIN_GAP_MS so the first one may run at once), and no OTA is running. Animations do not defer it.
bool panelHealthRestartDue(uint32_t nowMs, uint32_t lastHealthRestartMs, int consecutiveBad, bool otaBusy);

// Why a restart ran. Manual: serial `p` / `I`, and the one test restart at boot (hal/panel_heal.h).
enum class PanelRestartKind : uint8_t { None = 0, Timer, Health, Manual };
const char *panelRestartKindName(PanelRestartKind k);   // "none" "timer" "health" "manual"

struct PanelHealBlocks {
  bool animating = false;   // the power-on greeting is playing (defers the timer only)
  bool otaBusy = false;     // OTA download / flash write (blocks both)
  bool safeMode = false;    // crash guard safe mode (blocks both)
};

// The loop-side state: when the last restart and health check ran, the failed-check run and the counters that
// /api/status reports. One instance, loop task only.
class PanelHeal {
 public:
  void begin(uint32_t nowMs);
  // True once per PANEL_HEALTH_CHECK_MS (and records the time): run the register check now, then noteHealth().
  bool healthCheckDue(uint32_t nowMs);
  // Result of one check. Returns true for the first failure of a run (the caller logs that one only).
  bool noteHealth(bool ok, uint32_t nowMs);
  // What to do now: None, Timer or Health. A health restart wins over the timer.
  PanelRestartKind due(uint32_t nowMs, const PanelHealBlocks &b) const;
  // Any restart (also Manual): the timer counts from here; a health restart also starts the rate limit and clears
  // the failed-check run.
  void restarted(PanelRestartKind k, uint32_t nowMs);

  int consecutiveBad() const { return bad_; }
  uint32_t checks() const { return checks_; }
  uint32_t failedChecks() const { return fails_; }
  bool lastCheckOk() const { return lastOk_; }
  bool everFailed() const { return everFailed_; }
  uint32_t lastFailMs() const { return lastFailMs_; }
  uint32_t lastRestartMs() const { return lastRestartMs_; }

 private:
  uint32_t lastRestartMs_ = 0, lastHealthRestartMs_ = 0, lastCheckMs_ = 0, lastFailMs_ = 0;
  bool checked_ = false, lastOk_ = true, everFailed_ = false;
  int bad_ = 0;
  uint32_t checks_ = 0, fails_ = 0;
};

// /api/status "panel" (ARCHITECTURE section 4). Filled by the board; the simulator leaves it at the defaults.
struct PanelStatus {
  bool ok = false;               // a panel object is running (false: none was built, or a rebuild failed)
  uint32_t restarts = 0;         // all display restarts since boot
  uint32_t timerRestarts = 0, healthRestarts = 0, manualRestarts = 0;
  uint32_t inPlace = 0;          // of all restarts: done in place because internal DMA RAM was low
  uint32_t failed = 0;           // restarts that left no panel
  std::string lastResult;        // "rebuilt" / "in place" / "failed"; "" = none yet
  uint32_t lastDarkUs = 0, maxDarkUs = 0;   // output stopped -> running again
  int64_t lastRestartAgoS = -1;  // -1 = none since boot (null in the JSON)
  std::string bootTest;          // the test restart at boot: "rebuilt" / "in place" / "failed" / "skipped" / ""
  bool healthOk = false;         // the latest register check
  std::string health;            // "ok", or the first thing that was off
  uint32_t healthChecks = 0, healthFails = 0;   // checks since boot, and how many failed
  std::string lastFail;          // the reason of the latest failed check ("" = none since boot)
  int64_t lastFailAgoS = -1;     // -1 = none (null)
};
