#include "registry.h"

#include <string.h>

#include "config.h"

// Rotation and the setup page list screens in this order (the default playlist order; alerts that come up together
// queue in this order too, so the Phase 4 alerts come after CALLING YOU, LOGGED and severe weather: net first, it is
// time-bound). Later phases add a file and a line here. At most 32 (Rotation's alert bit mask).
static const ScreenDef *const SCREENS[] = {
    &SCREEN_CLOCK,      &SCREEN_BOOT,     &SCREEN_TEST,       &SCREEN_WEATHER_NOW, &SCREEN_FORECAST, &SCREEN_SUN_MOON,
    &SCREEN_NIGHT_SKY,  &SCREEN_BANDS,    &SCREEN_SEVERE,     &SCREEN_SPACE,       &SCREEN_ONAIR,    &SCREEN_DECODES,
    &SCREEN_DECODE_CALL, &SCREEN_LOGGED,  &SCREEN_TODAY,     &SCREEN_NET_SOON,   &SCREEN_DX_WATCH,    &SCREEN_POTA_WATCH, &SCREEN_MILESTONE,
    &SCREEN_POTA,       &SCREEN_DX_SPOT,  &SCREEN_NET,        &SCREEN_CONTEST,     &SCREEN_LOGBOOK,
    &SCREEN_CUSTOM_TEXT, &SCREEN_ANNIVERSARY};
static_assert(sizeof(SCREENS) / sizeof(SCREENS[0]) <= 32, "Rotation keeps alerts in a 32-bit mask");

const ScreenDef *const *allScreens(size_t &n) {
  n = sizeof(SCREENS) / sizeof(SCREENS[0]);
  return SCREENS;
}

const ScreenDef *findScreen(const char *id) {
  if (!id) return nullptr;
  for (const ScreenDef *d : SCREENS)
    if (!strcmp(d->id, id)) return d;
  return nullptr;
}

bool screenEnabledByDefault(const char *id) {
  return id && strcmp(id, "boot") != 0 && strcmp(id, "test") != 0 && strcmp(id, "contest") != 0;
}

static const char *const GROUP_TITLES[SCREEN_GROUPS] = {"Station", "Weather and sky", "Radio conditions",
                                                        "On the air (WSJT-X)", "Spots and events"};
static const struct {
  const char *id;
  int group;
} GROUP_OF[] = {{"clock", 0},       {"logbook", 0},    {"milestone", 0},  {"custom_text", 0}, {"anniversary", 0},
                {"boot", 0},        {"test", 0},       {"weather_now", 1}, {"forecast", 1},   {"sun_moon", 1},
                {"night_sky", 1},   {"severe", 1},     {"bands", 2},      {"space", 2},       {"onair", 3},
                {"decodes", 3},     {"today", 3},      {"decode_call", 3}, {"logged", 3},     {"pota", 4},
                {"dx_spot", 4},     {"pota_watch", 4}, {"dx_watch", 4},   {"net", 4},         {"net_soon", 4},
                {"contest", 4}};

int screenGroup(const char *id) {
  if (id)
    for (const auto &g : GROUP_OF)
      if (!strcmp(g.id, id)) return g.group;
  return SCREEN_GROUPS;
}

const char *screenGroupTitle(int group) { return group >= 0 && group < SCREEN_GROUPS ? GROUP_TITLES[group] : ""; }

const char *timeSourceName(TimeSource s) {
  switch (s) {
    case TimeSource::Ntp: return "ntp";
    case TimeSource::Rtc: return "rtc";
    case TimeSource::None: break;
  }
  return "none";
}

int bootStageCount(const Settings &s) { return (int)s.prevCalls.size() + 1; }

int bootStageAt(const Settings &s, uint32_t msInScreen) {
  const int end = bootStageCount(s);
  const int st = (int)(msInScreen / BOOT_STAGE_MS);
  return st > end ? end : st;
}

uint32_t bootDurationMs(const Settings &s) { return (uint32_t)bootStageCount(s) * BOOT_STAGE_MS + BOOT_END_MS; }

int screenPages(const ScreenDef *d, const ScreenCtx &c) {
  const int n = d && d->pageCount ? d->pageCount(c) : 1;
  return n < 1 ? 1 : n;
}

uint32_t screenMinMs(const ScreenDef *d, const ScreenCtx &c) { return d && d->minMs ? d->minMs(c) : 0; }

uint32_t pageMsFor(uint32_t dwellMs, int pages) {
  if (pages <= 1) return dwellMs;   // a one-page screen keeps its dwell exactly (3 s is allowed)
  const uint32_t p = dwellMs / (uint32_t)pages;
  return p < PAGE_MIN_MS ? PAGE_MIN_MS : p;
}
