#pragma once
// Relay feeds on the board (ARCHITECTURE sections 7 and 8). Portable: the HAL (ESP32 fetch task, or the simulator)
// asks FeedRunner which feed is due, does the HTTPS GET itself, and hands the reply back; everything else (paths,
// parsing, backoff, freshness, the /api/status summary) is here and unit-tested.
//
// Every feed is optional: a failed poll keeps the last good data with its age; a screen drops out of rotation when
// its data is missing or older than the limit below.
#include <stddef.h>
#include <stdint.h>

#include <string>

#include "events.h"
#include "spots.h"
#include "wsjtx.h"

struct Settings;
enum class Units : uint8_t;

// State of one feed.
struct FeedState {
  bool ok = false;            // last poll succeeded
  int64_t lastOkEpoch = 0;    // when the last good reply arrived (0 = never / clock unknown)
  int lastErr = 0;            // HTTP status or negative transport error of the last failure
  uint32_t backoffS = 0;      // current retry delay after failures (0 = none)
  int fails = 0;              // consecutive failed polls
  bool stale = false;         // the relay said its copy is the last good one (upstream failing)
  bool scheduled = false;     // nextMs is meaningful
  uint32_t nextMs = 0;        // millis() of the next poll
  char err[48] = "";          // plain-English last error ("" = none)
  uint32_t pathHash = 0;      // hash of the last request's path (a different path = settings changed = poll now)
  bool havePath = false;
};

// Age of the last good reply in seconds, -1 if never fetched or the clock is unknown.
inline int64_t feedAgeS(const FeedState &f, int64_t now) {
  return (f.lastOkEpoch > 0 && now >= f.lastOkEpoch) ? now - f.lastOkEpoch : -1;
}
inline bool feedFresh(const FeedState &f, int64_t now, int64_t maxAgeS) {
  const int64_t a = feedAgeS(f, now);
  return a >= 0 && a <= maxAgeS;
}

enum FeedId : uint8_t { FEED_WX, FEED_ALERTS, FEED_BANDS, FEED_SPACE, FEED_POTA, FEED_DX, FEED_COUNT };
const char *feedName(FeedId id);   // "wx" "alerts" "bands" "space" "pota" "dx" (the /api/status.feeds keys)

constexpr int NIGHT_HOURS = 13;    // /v1/wx night.cloud: hourly 18:00 .. 06:00 local
constexpr int WX_HOURLY = 48;      // /v1/wx hourly.cloud (optional, 2026-12-20): 48 h from 12:00 local yesterday
constexpr int BAND_ROWS = 4;       // "80-40" "30-20" "17-15" "12-10"
extern const char *const BAND_NAMES[BAND_ROWS];

// ---- parsed payloads (missing fields keep the "unknown" values) ----
struct WxCurrent {
  bool have = false;
  bool haveT = false, haveRh = false, haveWind = false, haveFeels = false, haveGust = false;
  float t = 0, feels = 0, rh = 0, wind = 0, gust = 0;
  char dir[4] = "";
  int code = -1;      // WMO weather code, -1 unknown
  bool day = true;
};
struct WxDaily {
  char dow[4] = "";
  bool haveHi = false, haveLo = false;
  float hi = 0, lo = 0;
  int code = -1;
  int pop = -1;
};
struct WxData {
  int64_t ts = 0;       // relay build time
  bool siUnits = false; // units the board asked for when this arrived
  WxCurrent cur;
  WxDaily daily[3];
  int nDaily = 0;
  int8_t cloud[NIGHT_HOURS];   // % per hour from 18:00 local, -1 = null
  int nCloud = 0;
  int cloudAvg = -1;           // -1 = null
  // hourly.cloud: % per hour from hourlyT0 (epoch s), -1 = null; nHourly 0 = the relay did not send it (an older
  // relay): night.cloud is used instead
  int64_t hourlyT0 = 0;
  int8_t hourly[WX_HOURLY];
  int nHourly = 0;
  int32_t utcOffset = 0;
  bool haveOffset = false;
};
struct WxAlert {
  char event[48] = "";
  uint8_t sev = 0;   // 0 unknown, 1 Minor, 2 Moderate, 3 Severe, 4 Extreme
  char urg[12] = "";
  int64_t onset = 0, ends = 0;   // epoch s; ends 0 = until further notice
};
struct AlertsData {
  int64_t ts = 0;
  int n = 0;
  WxAlert a[3];
};
struct BandsData {
  int64_t ts = 0;
  int sfi = -1, a = -1, k = -1;
  int64_t updated = 0;
  char day[BAND_ROWS] = {0, 0, 0, 0};     // 'G' 'F' 'P', 0 = unknown
  char night[BAND_ROWS] = {0, 0, 0, 0};
};
struct SpaceData {
  int64_t ts = 0;
  float kp = -1, kpMax24 = -1;   // -1 = unknown
  char xray[8] = "", xrayMax6h[8] = "";
  int g = -1, r = -1;
};

// Feed data for the screens (ScreenCtx::data).
struct DataStore {
  WxData wx;
  AlertsData alerts;
  BandsData bands;
  SpaceData space;
  SpotList pota, dx;   // /v1/pota, /v1/dx (Phase 4): at most 20 each, as the relay ordered them
  FeedState feed[FEED_COUNT];
  WsjtxState wsjtx;   // UDP from WSJT-X (not a relay feed; written by the loop task / the simulator's UDP thread)
  BoardEvents ev;     // Phase 4 alerts, spot turns and the logbook snapshot (core/events.h; loop task only)
};

// ARCHITECTURE section 8: data older than this drops the screens that need it.
int64_t feedMaxAgeS(FeedId id);   // wx 2 h, alerts 15 min, bands 6 h, space 1 h, pota / dx 15 min
// Age of the DATA: now - the relay's ts (so a relay "stale" copy shows its real age); the board's receive time if
// ts is missing or ahead of the board's clock. -1 = no data or no clock.
int64_t dataAgeS(const DataStore &d, FeedId id, int64_t now);
bool dataFresh(const DataStore &d, FeedId id, int64_t now);

// ---- parsing (exposed for tests). false = not a valid v:1 reply; `err` says why ----
bool parseFeed(FeedId id, const char *body, size_t len, DataStore &d, bool siUnits, int &pollS, bool &stale,
               std::string &err);

// ---- helpers for screens ----
int xrayRank(const char *cls);      // "C1.0" -> 2 (A0 B1 C2 M3 X4), -1 if unknown
const char *wmoKind(int code, bool day);   // v2.py ICON_KINDS name for a WMO code ("rain", "clear_night", ...)
const char *wmoForecastKind(int code);      // the daytime picture (forecast rows are days)
bool feedEnabled(FeedId id, const Settings &s);
// Relay path with query, e.g. "/v1/wx?lat=43.16&lon=-77.61&units=us". false if the feed is off (or `out` is too
// small). POTA / DX: bands, modes, rbn (POTA) and the watch lists (calls=, DX pfx=; spots.h).
bool feedPath(FeedId id, const Settings &s, char *out, size_t n);
constexpr size_t FEED_PATH_MAX = 640;   // the longest path: /v1/dx with 30 watched calls and 20 prefixes
// The spot list behind a spot feed (FEED_POTA / FEED_DX).
inline const SpotList &spotList(const DataStore &d, SpotKind k) { return k == SpotKind::Pota ? d.pota : d.dx; }
inline FeedId spotFeed(SpotKind k) { return k == SpotKind::Pota ? FEED_POTA : FEED_DX; }
// Fresh spots for a spot screen, in screen order (orderedSpots): the feed is on, its data at most 15 min old, each
// spot at most spots.maxSpotAgeMin old. Returns the count.
int freshSpots(const DataStore &d, const Settings &s, SpotKind k, int64_t now, const Spot *out[SPOTS_MAX]);

// /api/status "feeds": {"wx":{"ok":true,"ageS":240,"stale":false,"err":""}, ...}
std::string feedsStatusJson(const Settings &s, const DataStore &d, int64_t now);

// ---- scheduling ----
struct FeedRequest {
  FeedId id = FEED_WX;
  char path[FEED_PATH_MAX] = "";
  bool siUnits = false;
};

class FeedRunner {
 public:
  // The next feed to poll now, one at a time. false = nothing due.
  bool due(const Settings &s, DataStore &d, uint32_t nowMs, FeedRequest &out);
  // Result of the GET (`status` = HTTP status, or <= 0 for a transport error). Returns true for a good relay poll
  // (2xx, JSON, v == 1), which is also what the OTA rollback gate counts.
  bool complete(DataStore &d, const FeedRequest &req, int status, const char *body, size_t len, uint32_t nowMs,
                int64_t epoch, bool pendingVerify = false);
  // WiFi came back: forget the backoff and poll everything at once.
  void networkUp(DataStore &d);
  bool lastPollGood() const { return lastGood_; }
  bool anyGoodPoll() const { return anyGood_; }

 private:
  bool lastGood_ = false, anyGood_ = false;
};

// Minimum seconds between polls of one feed (the relay's `poll` is honoured but never below this).
uint32_t feedMinPollS(FeedId id);
uint32_t feedDefaultPollS(FeedId id);
