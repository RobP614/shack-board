#pragma once
// Screen registry (ARCHITECTURE section 2). One file per screen in core/screens/; each defines a ScreenDef and is
// listed in registry.cpp. The setup page's Screens tab and demo mode are built from GET /api/screens.
#include <stddef.h>
#include <stdint.h>

#include "../feeds.h"
#include "../frame.h"
#include "../settings.h"

enum class Tier : uint8_t { Alert = 1, Live = 2, Ambient = 3 };
enum class TimeSource : uint8_t { None, Ntp, Rtc };
const char *timeSourceName(TimeSource s);   // "none" / "ntp" / "rtc"

// Wall clock as the board knows it.
struct Clock {
  int64_t epoch = 0;   // UTC seconds
  TimeSource source = TimeSource::None;
  bool valid() const { return source != TimeSource::None && epochPlausible(epoch); }
};

struct ScreenCtx {
  const Settings &s;
  const Clock &now;
  const DataStore &data;
  uint32_t msInScreen;
  bool demo;
  int page = 0;        // 0-based; rotation splits the dwell between a screen's pages (screenPages)
  uint32_t nowMs = 0;  // millis(): WSJT-X state and events are timed on it (the wall clock may be unknown)
};

struct ScreenDef {
  const char *id;            // "clock", "boot", ... stable, used in settings and the API
  const char *title;         // shown on the setup page
  Tier tier;
  uint16_t defaultDwellS;    // clock 20, others 8
  bool (*available)(const ScreenCtx &);   // false = drops out of rotation (stale/missing data)
  void (*render)(Frame &, const ScreenCtx &);
  const char *optionsSchema; // JSON string describing per-screen options for the setup page ("[]" if none)
  int (*pageCount)(const ScreenCtx &);   // pages to show (docs/LEGIBILITY.md: at most 2 per item); nullptr = 1
  // Alert screens only. true = stays up for as long as it is available (ON AIR during a QSO) instead of for its
  // dwell, ahead of every other alert except the preemptsHold ones. ARCHITECTURE section 9.
  bool holds = false;
  // Alert screens and alertNow screens. true = interrupts a holding alert for its dwell when it becomes available (or
  // alertNow turns true), then the hold comes back if still available (CALLING YOU, LOGGED: the QSO's own news, shown
  // during the QSO; severe: a new warning).
  bool preemptsHold = false;
  // Optional: the least time the screen needs on the panel (custom_text: one pass of every line). The rotation keeps it
  // up for max(its dwell over its pages, this). nullptr = no minimum.
  uint32_t (*minMs)(const ScreenCtx &) = nullptr;
  // Optional, for a non-alert screen that is sometimes news (anniversary: once on the day; severe and space weather: a
  // new or raised notice): while this returns true
  // the screen interrupts like a tier-1 alert (when it is also in the playlist), for its dwell. nullptr = never.
  bool (*alertNow)(const ScreenCtx &) = nullptr;   // not "interrupts": that is an Arduino macro
};

// Paging (docs/LEGIBILITY.md section 3): a screen's pages split its dwell evenly, at least PAGE_MIN_MS each, so a
// screen stays max(dwell, pages * PAGE_MIN_MS). "Show now" and every new turn in the rotation start at page 1.
constexpr uint32_t PAGE_MIN_MS = 4000;
int screenPages(const ScreenDef *d, const ScreenCtx &c);     // >= 1
uint32_t pageMsFor(uint32_t dwellMs, int pages);              // max(dwellMs / pages, PAGE_MIN_MS); 1 page: dwellMs
inline uint32_t screenMsFor(uint32_t dwellMs, int pages) { return pageMsFor(dwellMs, pages) * (uint32_t)pages; }
uint32_t screenMinMs(const ScreenDef *d, const ScreenCtx &c);   // ScreenDef::minMs, 0 when there is none
inline int pageAt(uint32_t msInScreen, uint32_t dwellMs, int pages) {
  return (int)((msInScreen / pageMsFor(dwellMs, pages)) % (uint32_t)pages);
}

const ScreenDef *const *allScreens(size_t &n);
const ScreenDef *findScreen(const char *id);
// Default `enabled` for a new screens[] entry: false for the power-on greeting and the test pattern (they are shown
// on demand) and for the contest screen (owner decision, docs/PHASE4_PLAN.md), true for everything else. A saved
// playlist that predates a screen gets it appended with these defaults (settings.cpp).
bool screenEnabledByDefault(const char *id);
// Screen groups (owner decision 2026-12-20): the setup page's sections on the Screens tab, in this order. The rotation
// goes through the groups in this order and through each group by `order`, so the board follows the page.
// 0 Station, 1 Weather and sky, 2 Radio conditions, 3 On the air (WSJT-X), 4 Spots and events.
constexpr int SCREEN_GROUPS = 5;
int screenGroup(const char *id);           // 0..SCREEN_GROUPS-1; SCREEN_GROUPS for an id not in the table
const char *screenGroupTitle(int group);   // "" when out of range

// Screens defined in their own files.
extern const ScreenDef SCREEN_CLOCK;
extern const ScreenDef SCREEN_BOOT;
extern const ScreenDef SCREEN_TEST;
extern const ScreenDef SCREEN_WEATHER_NOW;
extern const ScreenDef SCREEN_FORECAST;
extern const ScreenDef SCREEN_SUN_MOON;
extern const ScreenDef SCREEN_NIGHT_SKY;
extern const ScreenDef SCREEN_BANDS;
extern const ScreenDef SCREEN_SEVERE;
extern const ScreenDef SCREEN_SPACE;
extern const ScreenDef SCREEN_ONAIR;
extern const ScreenDef SCREEN_DECODES;
extern const ScreenDef SCREEN_DECODE_CALL;
extern const ScreenDef SCREEN_LOGGED;
extern const ScreenDef SCREEN_TODAY;   // 2026-12-20: My station today (ambient)
// Phase 4 (docs/LEGIBILITY.md "Phase 4 screens"): alerts net_soon, dx_watch, pota_watch, milestone; live pota and
// dx_spot (while fresh spots exist); ambient net, contest (off by default), logbook.
extern const ScreenDef SCREEN_NET_SOON;
extern const ScreenDef SCREEN_DX_WATCH;
extern const ScreenDef SCREEN_POTA_WATCH;
extern const ScreenDef SCREEN_MILESTONE;
extern const ScreenDef SCREEN_POTA;
extern const ScreenDef SCREEN_DX_SPOT;
extern const ScreenDef SCREEN_NET;
extern const ScreenDef SCREEN_CONTEST;
extern const ScreenDef SCREEN_LOGBOOK;
// Phase 5: Dad's own lines (ambient).
extern const ScreenDef SCREEN_CUSTOM_TEXT;
// Phase 5: the license anniversary (ambient; interrupts once on the day).
extern const ScreenDef SCREEN_ANNIVERSARY;

// Boot sequence timing (v2.py boot(): 900 ms per call, then boot_end for 2.5 s).
int bootStageCount(const Settings &s);                    // prevCalls + call
int bootStageAt(const Settings &s, uint32_t msInScreen);  // stage shown at that time; bootStageCount = boot_end
uint32_t bootDurationMs(const Settings &s);

// The hardware test card: page 1 the first-light pattern, pages 2-4 v2.py testcard() (font comparison).
constexpr int TEST_PAGES = 4;
