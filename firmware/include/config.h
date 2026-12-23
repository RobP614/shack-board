#pragma once
// Build-time constants (portable: used by src/core, src/hal, the native tests and the simulator).
// Adapted from the Bills Board config.h; game/relay constants removed, SB_ macro prefix.
#include <stddef.h>
#include <stdint.h>

// Set by tools/version.py (env SB_VERSION). Fallback only for builds that skip the script (simulator).
#ifndef FW_VERSION
#define FW_VERSION "0.0.0-sim"
#endif

#ifndef SB_CHANNEL
#define SB_CHANNEL "stable"   // normally set per-env in platformio.ini (dev/demo = beta, gift = stable)
#endif

constexpr int PANEL_W = 64;
constexpr int PANEL_H = 32;

// Set true if the picture shows upside down (text upright with the panel power cables at the bottom).
constexpr bool ROTATE_180 = false;

// Maximum HUB75 brightness (library scale 0..255). Bills' value (Waveshare demo value), NOT measured on the P3
// panel yet: raise only after measuring current or a comfort check (CLAUDE.md). display.brightDay/brightNight are
// clamped to it.
constexpr uint8_t BRIGHTNESS_CAP = 90;
constexpr uint8_t BRIGHTNESS_DAY_DEFAULT = BRIGHTNESS_CAP;
constexpr uint8_t BRIGHTNESS_NIGHT_DEFAULT = 38;
static_assert(BRIGHTNESS_NIGHT_DEFAULT <= BRIGHTNESS_DAY_DEFAULT, "night must not be brighter than day");
constexpr uint32_t BRIGHTNESS_FADE_MS = 2000;     // day <-> night transition time

// Calibration mode (serial 'w'): full white, steps by CAL_STEP, never above the cap.
constexpr uint8_t CAL_START = 32;
constexpr uint8_t CAL_STEP = 8;
constexpr uint8_t CAL_MIN = 8;
constexpr uint8_t CAL_MAX = BRIGHTNESS_CAP;

// ---- Network ----
constexpr const char *WIFI_AP_SSID = "W2MXL-BOARD";   // captive-portal AP, open (no password)
constexpr const char *NTP_SERVER_1 = "pool.ntp.org";
constexpr const char *NTP_SERVER_2 = "time.nist.gov";
constexpr uint32_t HTTP_TIMEOUT_MS = 5000;
constexpr uint32_t BACKOFF_MIN_S = 10;        // fetch errors: 10, 20, 40 ... s
constexpr uint32_t BACKOFF_MAX_S = 60;        // ... capped at 1 min, so a recovered network is noticed quickly
constexpr uint32_t BOOT_HOLD_MS = 5000;       // hold BOOT this long: erase WiFi + reboot into the portal
constexpr uint16_t WEB_PORT = 80;

// OTA manifest per channel (ARCHITECTURE sections 5 and 7): the relay's copy at SB_RELAY_BASE/v1/firmware/<ch>.json
// first, the GitHub "channels" release directly as the fallback. The channel comes from system.updateChannel.
#define OTA_MANIFEST_BASE "https://github.com/RobP614/shack-board/releases/download/channels/"

// Relay (ARCHITECTURE section 7). Override per build with -DSB_RELAY_BASE=\"https://...\" (no trailing slash).
#ifndef SB_RELAY_BASE
#define SB_RELAY_BASE "https://shack-relay.robp614.workers.dev"
#endif
constexpr uint32_t FEED_HTTP_TIMEOUT_MS = 8000;   // one relay GET (connect + reply)
constexpr size_t FEED_MAX_BODY = 12288;           // relay replies: ~1 KB; pota / dx (20 spots) ~4 KB, ~8 KB worst case

// ---- WiFi recovery (Bills rules) ----
// New (unverified) credentials, core/new_wifi.h: a saved network that has never connected (a mistyped password, a
// 5 GHz-only network) gets NEW_WIFI_GIVEUP_MS to connect, then the setup portal opens again. With nobody using it the
// portal closes after NEW_WIFI_PORTAL_IDLE_MS without a phone joined (NEW_WIFI_PORTAL_MAX_MS at the latest) and the
// saved network is tried again: attempt, portal, attempt, ... A network that has connected once never reopens it.
constexpr uint32_t NEW_WIFI_GIVEUP_MS = 2UL * 60 * 1000;
constexpr uint32_t NEW_WIFI_PORTAL_IDLE_MS = 5UL * 60 * 1000;
constexpr uint32_t NEW_WIFI_PORTAL_MAX_MS = 15UL * 60 * 1000;
// WiFiManager's wait for a network saved in the portal (it runs on the loop task inside wm.process(), after a 2 s
// captive-portal delay). Its default is WiFi.waitForConnectResult()'s 60 s, longer than the 30 s task watchdog.
constexpr uint32_t WIFI_SAVE_CONNECT_TIMEOUT_S = 20;
// Saved network down (portal closed): disconnect + begin every 30 s, restart after 15 min continuously down.
constexpr uint32_t WIFI_RECONNECT_AFTER_MS = 30UL * 1000;
constexpr uint32_t WIFI_RECONNECT_EVERY_MS = 30UL * 1000;
constexpr uint32_t WIFI_RESTART_AFTER_MS = 15UL * 60 * 1000;

// ---- OTA ----
constexpr int OTA_HOUR = 3;                       // nightly check from 03:00 local (station.tz) ...
constexpr int OTA_JITTER_MAX_S = 45 * 60;         // ... plus a random 0..45 min
constexpr int OTA_WINDOW_END_MIN = 4 * 60 + 30;   // retries stop at 04:30 local
constexpr uint32_t OTA_RETRY_MS = 10UL * 60 * 1000;             // failed nightly check: retry every 10 min
constexpr uint32_t OTA_VALIDATE_TIMEOUT_MS = 20UL * 60 * 1000;  // new image must validate within 20 min
constexpr uint32_t PENDING_VERIFY_BACKOFF_MAX_S = 60;           // while pending verify, retries at most this far apart
constexpr int OTA_MAX_ATTEMPTS = 3;               // a version that failed this many installs is skipped
constexpr uint32_t OTA_STALL_MS = 30000;          // download stalls longer than this: give up (keep running)
// Owner "update now" switch (manifest `now: true`): checked every 5 min + 0..60 s.
constexpr uint32_t OTA_NOW_INTERVAL_MS = 5UL * 60 * 1000;
constexpr uint32_t OTA_NOW_JITTER_MAX_MS = 60UL * 1000;
constexpr int OTA_NOW_MAX_DL_FAILS = 3;

// ---- Hardening (Bills) ----
constexpr uint32_t WDT_TIMEOUT_S = 30;                    // task watchdog
constexpr uint32_t WDT_BLOCKING_MAX_MS = 75UL * 1000;     // supervised limit for one blocking network/flash call
static_assert(2 + WIFI_SAVE_CONNECT_TIMEOUT_S + 5 <= WDT_TIMEOUT_S, "a portal save must finish well inside the watchdog");
constexpr int CRASH_LIMIT = 3;                            // abnormal resets ...
constexpr uint32_t CRASH_WINDOW_S = 10 * 60;              // ... within this window = safe mode
constexpr uint32_t SAFE_EXIT_S = 30 * 60;                 // safe mode ends after this long without a crash

// ---- Panel self-heal (Bills Board, core/panel_reinit.h) ----
// The panel has gone dark while the controller kept running (both boards; cause not found). Every PANEL_REINIT_MS the
// display is fully restarted (panel object deleted and rebuilt: FM6126A init, LCD_CAM + GDMA setup, frame buffers)
// and the last frame redrawn. Deferred while the power-on greeting plays; never during an OTA download or in safe
// mode. Dark for about 15 ms (Bills bench). 0 = off.
constexpr uint32_t PANEL_REINIT_MS = 5UL * 60 * 1000;
// Register health check (LCD_CAM clock on and running, every HUB75 pin still routed to its LCD signal) every
// PANEL_HEALTH_CHECK_MS. PANEL_HEALTH_FAILS failed checks in a row = restart now (not deferred by the greeting: the
// panel is already dark), at most once per PANEL_HEALTH_MIN_GAP_MS; never during OTA or in safe mode.
constexpr uint32_t PANEL_HEALTH_CHECK_MS = 1000;
constexpr int PANEL_HEALTH_FAILS = 2;
constexpr uint32_t PANEL_HEALTH_MIN_GAP_MS = 60UL * 1000;
// A rebuild frees and re-allocates about 35 KB of internal DMA RAM. Below these (measured before the teardown) the
// restart is done in place instead (no allocation: DMA stop/start, FM6126A init, control bits rebuilt).
constexpr uint32_t PANEL_REBUILD_MIN_FREE = 48UL * 1024;
constexpr uint32_t PANEL_REBUILD_MIN_BLOCK = 16UL * 1024;
// Serial `I <n>`: n restarts back to back (heap before / after shows a leak).
constexpr int PANEL_STRESS_DEFAULT = 100;
constexpr int PANEL_STRESS_MAX = 500;

// ---- Screens ----
constexpr uint32_t BOOT_STAGE_MS = 900;        // v2.py boot(): each call lights for 900 ms ...
constexpr uint32_t BOOT_END_MS = 2500;         // ... then the call at 2x over SINCE <year> (boot_end)
