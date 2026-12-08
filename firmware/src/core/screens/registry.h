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
};

struct ScreenDef {
  const char *id;            // "clock", "boot", ... stable, used in settings and the API
  const char *title;         // shown on the setup page
  Tier tier;
  uint16_t defaultDwellS;    // clock 20, others 8
  bool (*available)(const ScreenCtx &);   // false = drops out of rotation (stale/missing data)
  void (*render)(Frame &, const ScreenCtx &);
  const char *optionsSchema; // JSON string describing per-screen options for the setup page ("[]" if none)
};

const ScreenDef *const *allScreens(size_t &n);
const ScreenDef *findScreen(const char *id);
// Default `enabled` for a new screens[] entry: false for the power-on greeting and the test pattern (they are shown
// on demand), true for everything else.
bool screenEnabledByDefault(const char *id);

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

// Boot sequence timing (ham.py boot.gif: 900 ms per earlier call, 1800 ms for the current one).
int bootStageCount(const Settings &s);                    // prevCalls + call
int bootStageAt(const Settings &s, uint32_t msInScreen);  // stage shown at that time (stays on the last)
uint32_t bootDurationMs(const Settings &s);
