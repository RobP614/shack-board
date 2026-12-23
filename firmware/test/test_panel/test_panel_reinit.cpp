// Panel self-heal scheduling (core/panel_reinit.*). The first five tests are the Bills Board panel_reinit tests,
// ported unchanged; the rest cover this board's PanelHeal state (safe mode, check cadence, counters).
#include <unity.h>

#include "config.h"
#include "core/panel_reinit.h"

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------------ free functions (Bills)
static void test_panel_reinit_interval() {
  TEST_ASSERT_EQUAL_UINT32(5UL * 60 * 1000, PANEL_REINIT_MS);   // default: every 5 minutes
  const uint32_t boot = 12000;
  TEST_ASSERT_FALSE(panelReinitDue(boot, boot, false, false));
  TEST_ASSERT_FALSE(panelReinitDue(boot + PANEL_REINIT_MS - 1, boot, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(boot + PANEL_REINIT_MS, boot, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(boot + 3 * PANEL_REINIT_MS, boot, false, false));   // late loop: still runs
  const uint32_t last = boot + PANEL_REINIT_MS;   // after the restart, the next one is a full interval later
  TEST_ASSERT_FALSE(panelReinitDue(last + 1, last, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(last + PANEL_REINIT_MS, last, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(1000, 0, false, false, 1000));   // custom interval; 0 = off
  TEST_ASSERT_FALSE(panelReinitDue(999, 0, false, false, 1000));
  TEST_ASSERT_FALSE(panelReinitDue(0xFFFFFFFFu, 0, false, false, 0));
}

static void test_panel_reinit_defers_during_animation() {
  const uint32_t last = 1000, due = last + PANEL_REINIT_MS;
  TEST_ASSERT_FALSE(panelReinitDue(due, last, true, false));
  TEST_ASSERT_FALSE(panelReinitDue(due + 15000, last, true, false));
  TEST_ASSERT_TRUE(panelReinitDue(due + 15020, last, false, false));    // first loop after it ends: runs at once
  TEST_ASSERT_FALSE(panelReinitDue(last + 1000, last, false, false));   // not due: an ending animation does nothing
  // simulated loop: a 20 s animation that starts just before the restart is due
  uint32_t lastReinit = last, ranAt = 0;
  int reinits = 0;
  const uint32_t animStart = due - 2000, animEnd = due + 18000;
  for (uint32_t t = last; t <= due + 60000; t += 20) {
    const bool animating = t >= animStart && t < animEnd;
    if (panelReinitDue(t, lastReinit, animating, false)) {
      TEST_ASSERT_FALSE(animating);
      lastReinit = ranAt = t;
      reinits++;
    }
  }
  TEST_ASSERT_EQUAL(1, reinits);
  TEST_ASSERT_EQUAL_UINT32(animEnd, ranAt);
}

static void test_panel_reinit_never_during_ota() {
  const uint32_t last = 0, due = PANEL_REINIT_MS;
  TEST_ASSERT_FALSE(panelReinitDue(due, last, false, true));
  TEST_ASSERT_FALSE(panelReinitDue(due + 10UL * 60 * 1000, last, false, true));   // long download: still never
  TEST_ASSERT_FALSE(panelReinitDue(due, last, true, true));
  TEST_ASSERT_TRUE(panelReinitDue(due + 10UL * 60 * 1000, last, false, false));    // download ended: runs
  TEST_ASSERT_FALSE(panelReinitDue(due + 1, last, false, true));
}

static void test_panel_reinit_millis_wrap() {
  const uint32_t last = 0xFFFFFFFFu - 60000;   // millis() wraps 60 s after the last restart
  TEST_ASSERT_FALSE(panelReinitDue(last + 120000, last, false, false));
  TEST_ASSERT_TRUE(panelReinitDue(last + PANEL_REINIT_MS, last, false, false));
  TEST_ASSERT_FALSE(panelReinitDue(last + PANEL_REINIT_MS, last, true, false));
}

static void test_panel_health_restart() {
  const uint32_t boot = 5000;
  const uint32_t never = boot - PANEL_HEALTH_MIN_GAP_MS;
  TEST_ASSERT_EQUAL(2, PANEL_HEALTH_FAILS);
  TEST_ASSERT_FALSE(panelHealthRestartDue(boot, never, 0, false));   // healthy
  TEST_ASSERT_FALSE(panelHealthRestartDue(boot, never, 1, false));   // one bad read: could be a glitch, wait
  TEST_ASSERT_TRUE(panelHealthRestartDue(boot, never, 2, false));    // two in a row: restart at once
  TEST_ASSERT_TRUE(panelHealthRestartDue(boot, never, 9, false));
  TEST_ASSERT_FALSE(panelHealthRestartDue(boot, never, 2, true));    // never during OTA
  const uint32_t restarted = boot;   // rate limit: at most once per PANEL_HEALTH_MIN_GAP_MS
  TEST_ASSERT_FALSE(panelHealthRestartDue(restarted + 2000, restarted, 2, false));
  TEST_ASSERT_FALSE(panelHealthRestartDue(restarted + PANEL_HEALTH_MIN_GAP_MS - 1, restarted, 60, false));
  TEST_ASSERT_TRUE(panelHealthRestartDue(restarted + PANEL_HEALTH_MIN_GAP_MS, restarted, 60, false));
  const uint32_t late = 0xFFFFFFFFu - 1000;   // millis() wrap
  TEST_ASSERT_FALSE(panelHealthRestartDue(late + 30000, late, 2, false));
  TEST_ASSERT_TRUE(panelHealthRestartDue(late + PANEL_HEALTH_MIN_GAP_MS, late, 2, false));
  // simulated loop: 1 s checks, the panel breaks at t=10 s and a restart fixes it
  uint32_t lastHealth = 0 - PANEL_HEALTH_MIN_GAP_MS, fixedAt = 0;
  int bad = 0, restarts = 0;
  bool broken = false;
  for (uint32_t t = 0; t <= 30000; t += PANEL_HEALTH_CHECK_MS) {
    if (t == 10000) broken = true;
    bad = broken ? bad + 1 : 0;
    if (panelHealthRestartDue(t, lastHealth, bad, false)) {
      restarts++;
      lastHealth = fixedAt = t;
      bad = 0;
      broken = false;
    }
  }
  TEST_ASSERT_EQUAL(1, restarts);
  TEST_ASSERT_EQUAL_UINT32(11000, fixedAt);   // dark for about 1-2 s
}

// ------------------------------------------------------------------ PanelHeal (this board)
static PanelHealBlocks none() { return PanelHealBlocks(); }

static void test_panel_heal_check_cadence() {
  PanelHeal h;
  h.begin(1000);
  TEST_ASSERT_TRUE(h.healthCheckDue(1000));    // first call checks at once
  TEST_ASSERT_FALSE(h.healthCheckDue(1500));
  TEST_ASSERT_FALSE(h.healthCheckDue(1999));
  TEST_ASSERT_TRUE(h.healthCheckDue(2000));
  TEST_ASSERT_FALSE(h.healthCheckDue(2000));   // once per interval
  TEST_ASSERT_TRUE(h.healthCheckDue(9000));    // a slow loop: one check, not a burst
  TEST_ASSERT_FALSE(h.healthCheckDue(9100));
}

static void test_panel_heal_counts_and_first_failure() {
  PanelHeal h;
  h.begin(0);
  TEST_ASSERT_FALSE(h.noteHealth(true, 1000));
  TEST_ASSERT_TRUE(h.lastCheckOk());
  TEST_ASSERT_FALSE(h.everFailed());
  TEST_ASSERT_TRUE(h.noteHealth(false, 2000));    // first of a run: log it
  TEST_ASSERT_FALSE(h.noteHealth(false, 3000));   // the rest of the run: quiet
  TEST_ASSERT_EQUAL(2, h.consecutiveBad());
  TEST_ASSERT_FALSE(h.lastCheckOk());
  TEST_ASSERT_FALSE(h.noteHealth(true, 4000));
  TEST_ASSERT_EQUAL(0, h.consecutiveBad());
  TEST_ASSERT_TRUE(h.noteHealth(false, 5000));    // a new run logs again
  TEST_ASSERT_EQUAL_UINT32(5, h.checks());
  TEST_ASSERT_EQUAL_UINT32(3, h.failedChecks());
  TEST_ASSERT_TRUE(h.everFailed());
  TEST_ASSERT_EQUAL_UINT32(5000, h.lastFailMs());
}

static void test_panel_heal_timer_and_health() {
  PanelHeal h;
  h.begin(1000);
  TEST_ASSERT_EQUAL(PanelRestartKind::None, h.due(1000 + PANEL_REINIT_MS - 1, none()));
  TEST_ASSERT_EQUAL(PanelRestartKind::Timer, h.due(1000 + PANEL_REINIT_MS, none()));
  PanelHealBlocks greeting;
  greeting.animating = true;
  TEST_ASSERT_EQUAL(PanelRestartKind::None, h.due(1000 + PANEL_REINIT_MS, greeting));
  h.restarted(PanelRestartKind::Timer, 1000 + PANEL_REINIT_MS);
  TEST_ASSERT_EQUAL(PanelRestartKind::None, h.due(1000 + PANEL_REINIT_MS + 1, none()));
  // broken at boot: two failed checks restart at once (the gap starts as elapsed), also during the greeting
  PanelHeal b;
  b.begin(3000);
  b.noteHealth(false, 3000);
  TEST_ASSERT_EQUAL(PanelRestartKind::None, b.due(3000, greeting));
  b.noteHealth(false, 4000);
  TEST_ASSERT_EQUAL(PanelRestartKind::Health, b.due(4000, greeting));
  b.restarted(PanelRestartKind::Health, 4000);
  TEST_ASSERT_EQUAL(0, b.consecutiveBad());
  TEST_ASSERT_EQUAL_UINT32(4000, b.lastRestartMs());
  // still failing after the restart: the next health restart waits out the gap; the timer counts from the restart
  b.noteHealth(false, 5000);
  b.noteHealth(false, 6000);
  TEST_ASSERT_EQUAL(PanelRestartKind::None, b.due(6000, none()));
  TEST_ASSERT_EQUAL(PanelRestartKind::None, b.due(4000 + PANEL_HEALTH_MIN_GAP_MS - 1, none()));
  TEST_ASSERT_EQUAL(PanelRestartKind::Health, b.due(4000 + PANEL_HEALTH_MIN_GAP_MS, none()));
  // health wins over a timer that is due at the same moment
  PanelHeal w;
  w.begin(0);
  w.noteHealth(false, PANEL_REINIT_MS - 1000);
  w.noteHealth(false, PANEL_REINIT_MS);
  TEST_ASSERT_EQUAL(PanelRestartKind::Health, w.due(PANEL_REINIT_MS, none()));
}

static void test_panel_heal_blocked_by_ota_and_safe_mode() {
  PanelHeal h;
  h.begin(0);
  h.noteHealth(false, 1000);
  h.noteHealth(false, 2000);
  PanelHealBlocks ota;
  ota.otaBusy = true;
  PanelHealBlocks safe;
  safe.safeMode = true;
  const uint32_t late = 3 * PANEL_REINIT_MS;   // both triggers are due
  TEST_ASSERT_EQUAL(PanelRestartKind::None, h.due(late, ota));
  TEST_ASSERT_EQUAL(PanelRestartKind::None, h.due(late, safe));
  // checks still run and count while blocked (reported in /api/status)
  TEST_ASSERT_TRUE(h.healthCheckDue(late));
  h.noteHealth(false, late);
  TEST_ASSERT_EQUAL(3, h.consecutiveBad());
  // the block clears: the deferred restart runs at once
  TEST_ASSERT_EQUAL(PanelRestartKind::Health, h.due(late + 20, none()));
  // a manual restart (serial, boot test) resets the timer but not the health run or its rate limit
  h.restarted(PanelRestartKind::Manual, late + 20);
  TEST_ASSERT_EQUAL(3, h.consecutiveBad());
  TEST_ASSERT_EQUAL(PanelRestartKind::Health, h.due(late + 40, none()));
  h.restarted(PanelRestartKind::Health, late + 40);
  h.noteHealth(true, late + 1040);
  TEST_ASSERT_EQUAL(PanelRestartKind::None, h.due(late + 40 + PANEL_REINIT_MS - 1, none()));
  TEST_ASSERT_EQUAL(PanelRestartKind::Timer, h.due(late + 40 + PANEL_REINIT_MS, none()));
}

static void test_panel_heal_day_of_loops() {
  // 24 h of 20 ms loops, healthy panel, a 30 s OTA download at 03:10: one timer restart per 5 min, none during the
  // download, no health restarts.
  PanelHeal h;
  h.begin(0);
  int timer = 0, health = 0, duringOta = 0;
  const uint32_t otaStart = (3 * 60 + 10) * 60000UL, otaEnd = otaStart + 30000;
  for (uint32_t t = 0; t < 24UL * 3600 * 1000; t += 20) {
    if (h.healthCheckDue(t)) h.noteHealth(true, t);
    PanelHealBlocks b;
    b.otaBusy = t >= otaStart && t < otaEnd;
    const PanelRestartKind k = h.due(t, b);
    if (k == PanelRestartKind::None) continue;
    if (b.otaBusy) duringOta++;
    if (k == PanelRestartKind::Timer) timer++;
    if (k == PanelRestartKind::Health) health++;
    h.restarted(k, t);
  }
  TEST_ASSERT_EQUAL(0, duringOta);
  TEST_ASSERT_EQUAL(0, health);
  TEST_ASSERT_INT_WITHIN(1, 24 * 12, timer);
  TEST_ASSERT_EQUAL_UINT32(24UL * 3600, h.checks());
  TEST_ASSERT_EQUAL_UINT32(0, h.failedChecks());
}

static void test_panel_restart_kind_names() {
  TEST_ASSERT_EQUAL_STRING("none", panelRestartKindName(PanelRestartKind::None));
  TEST_ASSERT_EQUAL_STRING("timer", panelRestartKindName(PanelRestartKind::Timer));
  TEST_ASSERT_EQUAL_STRING("health", panelRestartKindName(PanelRestartKind::Health));
  TEST_ASSERT_EQUAL_STRING("manual", panelRestartKindName(PanelRestartKind::Manual));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_panel_reinit_interval);
  RUN_TEST(test_panel_reinit_defers_during_animation);
  RUN_TEST(test_panel_reinit_never_during_ota);
  RUN_TEST(test_panel_reinit_millis_wrap);
  RUN_TEST(test_panel_health_restart);
  RUN_TEST(test_panel_heal_check_cadence);
  RUN_TEST(test_panel_heal_counts_and_first_failure);
  RUN_TEST(test_panel_heal_timer_and_health);
  RUN_TEST(test_panel_heal_blocked_by_ota_and_safe_mode);
  RUN_TEST(test_panel_heal_day_of_loops);
  RUN_TEST(test_panel_restart_kind_names);
  return UNITY_END();
}
