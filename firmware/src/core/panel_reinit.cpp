#include "panel_reinit.h"

bool panelReinitDue(uint32_t nowMs, uint32_t lastMs, bool animating, bool otaBusy, uint32_t intervalMs) {
  if (intervalMs == 0 || animating || otaBusy) return false;
  return (uint32_t)(nowMs - lastMs) >= intervalMs;
}

bool panelHealthRestartDue(uint32_t nowMs, uint32_t lastHealthRestartMs, int consecutiveBad, bool otaBusy) {
  if (otaBusy || consecutiveBad < PANEL_HEALTH_FAILS) return false;
  return (uint32_t)(nowMs - lastHealthRestartMs) >= PANEL_HEALTH_MIN_GAP_MS;
}

const char *panelRestartKindName(PanelRestartKind k) {
  switch (k) {
    case PanelRestartKind::None: return "none";
    case PanelRestartKind::Timer: return "timer";
    case PanelRestartKind::Health: return "health";
    case PanelRestartKind::Manual: return "manual";
  }
  return "?";
}

void PanelHeal::begin(uint32_t nowMs) {
  lastRestartMs_ = nowMs;
  lastHealthRestartMs_ = nowMs - PANEL_HEALTH_MIN_GAP_MS;   // a panel found broken at boot may be restarted at once
  lastCheckMs_ = nowMs;
  checked_ = false;
  bad_ = 0;
}

bool PanelHeal::healthCheckDue(uint32_t nowMs) {
  if (checked_ && (uint32_t)(nowMs - lastCheckMs_) < PANEL_HEALTH_CHECK_MS) return false;
  checked_ = true;
  lastCheckMs_ = nowMs;
  return true;
}

bool PanelHeal::noteHealth(bool ok, uint32_t nowMs) {
  checks_++;
  lastOk_ = ok;
  if (ok) {
    bad_ = 0;
    return false;
  }
  fails_++;
  everFailed_ = true;
  lastFailMs_ = nowMs;
  return ++bad_ == 1;
}

PanelRestartKind PanelHeal::due(uint32_t nowMs, const PanelHealBlocks &b) const {
  if (b.safeMode) return PanelRestartKind::None;
  if (panelHealthRestartDue(nowMs, lastHealthRestartMs_, bad_, b.otaBusy)) return PanelRestartKind::Health;
  if (panelReinitDue(nowMs, lastRestartMs_, b.animating, b.otaBusy)) return PanelRestartKind::Timer;
  return PanelRestartKind::None;
}

void PanelHeal::restarted(PanelRestartKind k, uint32_t nowMs) {
  lastRestartMs_ = nowMs;
  if (k == PanelRestartKind::Health) {
    lastHealthRestartMs_ = nowMs;
    bad_ = 0;
  }
}
