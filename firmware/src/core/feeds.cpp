#include "feeds.h"

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ota_policy.h"
#include "settings.h"

const char *const BAND_NAMES[BAND_ROWS] = {"80-40", "30-20", "17-15", "12-10"};

const char *feedName(FeedId id) {
  switch (id) {
    case FEED_WX: return "wx";
    case FEED_ALERTS: return "alerts";
    case FEED_BANDS: return "bands";
    case FEED_SPACE: return "space";
    default: break;
  }
  return "?";
}

int64_t feedMaxAgeS(FeedId id) {
  switch (id) {
    case FEED_WX: return 2 * 3600;
    case FEED_ALERTS: return 15 * 60;
    case FEED_BANDS: return 6 * 3600;
    case FEED_SPACE: return 3600;
    default: break;
  }
  return 0;
}

uint32_t feedDefaultPollS(FeedId id) {   // the relay TTLs (SPEC section 3)
  switch (id) {
    case FEED_WX: return 600;
    case FEED_ALERTS: return 180;
    case FEED_BANDS: return 3600;
    case FEED_SPACE: return 900;
    default: break;
  }
  return 600;
}

uint32_t feedMinPollS(FeedId id) {
  switch (id) {
    case FEED_WX: return 300;
    case FEED_ALERTS: return 60;
    case FEED_BANDS: return 600;
    case FEED_SPACE: return 300;
    default: break;
  }
  return 300;
}
static constexpr uint32_t FEED_MAX_POLL_S = 2 * 3600;

static int64_t dataTs(const DataStore &d, FeedId id) {
  switch (id) {
    case FEED_WX: return d.wx.ts;
    case FEED_ALERTS: return d.alerts.ts;
    case FEED_BANDS: return d.bands.ts;
    case FEED_SPACE: return d.space.ts;
    default: break;
  }
  return 0;
}

int64_t dataAgeS(const DataStore &d, FeedId id, int64_t now) {
  const FeedState &f = d.feed[id];
  if (f.lastOkEpoch <= 0 || !epochPlausible(now)) return -1;
  const int64_t ts = dataTs(d, id);
  if (epochPlausible(ts) && ts <= now) return now - ts;
  if (epochPlausible(ts)) return 0;   // relay clock ahead of ours
  return now >= f.lastOkEpoch ? now - f.lastOkEpoch : 0;
}

bool dataFresh(const DataStore &d, FeedId id, int64_t now) {
  const int64_t a = dataAgeS(d, id, now);
  return a >= 0 && a <= feedMaxAgeS(id);
}

// ---------------------------------------------------------------- helpers
int xrayRank(const char *c) {
  if (!c || !*c) return -1;
  switch (c[0] == 'a' || c[0] == 'b' || c[0] == 'c' || c[0] == 'm' || c[0] == 'x' ? c[0] - 32 : c[0]) {
    case 'A': return 0;
    case 'B': return 1;
    case 'C': return 2;
    case 'M': return 3;
    case 'X': return 4;
    default: break;
  }
  return -1;
}

const char *wmoKind(int code, bool day) {
  if (code == 0 || code == 1) return day ? "clear_day" : "clear_night";
  if (code == 2) return day ? "partly_day" : "partly_night";
  if (code == 45 || code == 48) return "fog";
  if (code >= 51 && code <= 57) return "drizzle";
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return "rain";
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "snow";
  if (code >= 95 && code <= 99) return "thunder";
  return "cloudy";   // 3 overcast, and anything unknown
}

const char *wmoForecastKind(int code) {
  const char *k = wmoKind(code, true);
  if (!strcmp(k, "clear_day")) return "clear";
  if (!strcmp(k, "partly_day")) return "partly";
  return k;
}

bool feedEnabled(FeedId id, const Settings &s) {
  switch (id) {
    case FEED_WX: return s.haveLocation;
    case FEED_ALERTS: return s.haveLocation && s.nwsAlerts;
    case FEED_BANDS:
    case FEED_SPACE: return true;
    default: break;
  }
  return false;
}

static void fmt2(double v, char *out, size_t n) {   // 2 decimals (about 1 km): cache hits and privacy
  double r = floor(v * 100.0 + 0.5) / 100.0;
  if (r == 0) r = 0;   // no "-0.00"
  snprintf(out, n, "%.2f", r);
}

bool feedPath(FeedId id, const Settings &s, char *out, size_t n) {
  if (!feedEnabled(id, s)) return false;
  char la[16], lo[16];
  fmt2(s.lat, la, sizeof la);
  fmt2(s.lon, lo, sizeof lo);
  switch (id) {
    case FEED_WX: snprintf(out, n, "/v1/wx?lat=%s&lon=%s&units=%s", la, lo, s.units == Units::Si ? "si" : "us"); break;
    case FEED_ALERTS: snprintf(out, n, "/v1/alerts?lat=%s&lon=%s", la, lo); break;
    case FEED_BANDS: snprintf(out, n, "/v1/bands"); break;
    case FEED_SPACE: snprintf(out, n, "/v1/space"); break;
    default: return false;
  }
  return true;
}

// ---------------------------------------------------------------- parsing
static bool num(JsonVariantConst v, float &out) {
  if (v.isNull() || v.is<bool>() || !v.is<float>()) return false;
  const float f = v.as<float>();
  if (!isfinite(f)) return false;
  out = f;
  return true;
}
static int intOr(JsonVariantConst v, int dflt) {
  float f;
  return num(v, f) ? (int)lroundf(f) : dflt;
}
static int64_t epochOr(JsonVariantConst v) {
  if (v.isNull() || v.is<bool>() || !v.is<int64_t>()) {
    float f;
    return num(v, f) ? (int64_t)f : 0;
  }
  return v.as<int64_t>();
}
static void copyUpper(char *dst, size_t n, const char *src) {
  size_t i = 0;
  for (; src && src[i] && i + 1 < n; i++) dst[i] = (src[i] >= 'a' && src[i] <= 'z') ? (char)(src[i] - 32) : src[i];
  dst[i] = 0;
}
static char rating(JsonVariantConst v) {
  const char *s = v | "";
  return (s[0] == 'G' || s[0] == 'F' || s[0] == 'P') && !s[1] ? s[0] : 0;
}
static uint8_t sevLevel(const char *s) {
  if (!strcmp(s, "Extreme")) return 4;
  if (!strcmp(s, "Severe")) return 3;
  if (!strcmp(s, "Moderate")) return 2;
  if (!strcmp(s, "Minor")) return 1;
  return 0;
}

static void parseWx(JsonObjectConst o, WxData &w) {
  JsonObjectConst c = o["cur"];
  if (!c.isNull()) {
    WxCurrent &cu = w.cur;
    cu.haveT = num(c["t"], cu.t);
    num(c["feels"], cu.feels);
    cu.haveRh = num(c["rh"], cu.rh);
    cu.haveWind = num(c["wind"], cu.wind);
    num(c["gust"], cu.gust);
    copyUpper(cu.dir, sizeof cu.dir, c["dir"] | "");
    cu.code = intOr(c["code"], -1);
    cu.day = c["day"] | true;
    cu.have = cu.haveT;
  }
  for (JsonVariantConst e : o["daily"].as<JsonArrayConst>()) {
    if (w.nDaily >= 3) break;
    if (!e.is<JsonObjectConst>()) continue;
    WxDaily &dd = w.daily[w.nDaily++];
    copyUpper(dd.dow, sizeof dd.dow, e["dow"] | "");
    dd.haveHi = num(e["hi"], dd.hi);
    dd.haveLo = num(e["lo"], dd.lo);
    dd.code = intOr(e["code"], -1);
    dd.pop = intOr(e["pop"], -1);
  }
  JsonObjectConst nt = o["night"];
  for (JsonVariantConst v : nt["cloud"].as<JsonArrayConst>()) {
    if (w.nCloud >= NIGHT_HOURS) break;
    const int x = intOr(v, -1);
    w.cloud[w.nCloud++] = (int8_t)(x < 0 ? -1 : x > 100 ? 100 : x);
  }
  w.cloudAvg = intOr(nt["cloudAvg"], -1);
  if (w.cloudAvg > 100) w.cloudAvg = 100;
  float off;
  w.haveOffset = num(o["utcOffset"], off);
  w.utcOffset = w.haveOffset ? (int32_t)off : 0;
}

static void parseAlerts(JsonObjectConst o, AlertsData &a) {
  for (JsonVariantConst e : o["alerts"].as<JsonArrayConst>()) {
    if (a.n >= 3) break;
    if (!e.is<JsonObjectConst>()) continue;
    const char *ev = e["event"] | "";
    if (!*ev) continue;
    WxAlert &x = a.a[a.n++];
    copyUpper(x.event, sizeof x.event, ev);
    x.sev = sevLevel(e["sev"] | "");
    snprintf(x.urg, sizeof x.urg, "%s", e["urg"] | "");
    x.onset = epochOr(e["onset"]);
    x.ends = epochOr(e["ends"]);
  }
}

static void parseBands(JsonObjectConst o, BandsData &b) {
  b.sfi = intOr(o["sfi"], -1);
  b.a = intOr(o["a"], -1);
  b.k = intOr(o["k"], -1);
  b.updated = epochOr(o["updated"]);
  JsonObjectConst bs = o["bands"];
  for (int i = 0; i < BAND_ROWS; i++) {
    b.day[i] = rating(bs[BAND_NAMES[i]]["d"]);
    b.night[i] = rating(bs[BAND_NAMES[i]]["n"]);
  }
}

static void parseSpace(JsonObjectConst o, SpaceData &s) {
  if (!num(o["kp"], s.kp)) s.kp = -1;
  if (!num(o["kpMax24"], s.kpMax24)) s.kpMax24 = -1;
  copyUpper(s.xray, sizeof s.xray, xrayRank(o["xray"] | "") >= 0 ? (o["xray"] | "") : "");
  copyUpper(s.xrayMax6h, sizeof s.xrayMax6h, xrayRank(o["xrayMax6h"] | "") >= 0 ? (o["xrayMax6h"] | "") : "");
  s.g = intOr(o["g"], -1);
  s.r = intOr(o["r"], -1);
}

bool parseFeed(FeedId id, const char *body, size_t len, DataStore &d, bool siUnits, int &pollS, bool &stale,
               std::string &err) {
  JsonDocument doc;
  if (!body || deserializeJson(doc, body, len) || !doc.is<JsonObject>()) {
    err = "bad reply (not JSON)";
    return false;
  }
  JsonObjectConst o = doc.as<JsonObjectConst>();
  if (intOr(o["v"], 0) != 1) {
    err = "unknown reply version";
    return false;
  }
  const int64_t ts = epochOr(o["ts"]);
  pollS = intOr(o["poll"], 0);
  stale = o["stale"] | false;
  switch (id) {
    case FEED_WX: {
      if (ts && d.wx.ts > ts && d.wx.siUnits == siUnits) break;   // older than what we have: keep ours
      WxData w;
      w.ts = ts;
      w.siUnits = siUnits;
      parseWx(o, w);
      d.wx = w;
      break;
    }
    case FEED_ALERTS: {
      if (ts && d.alerts.ts > ts) break;
      AlertsData a;
      a.ts = ts;
      parseAlerts(o, a);
      d.alerts = a;
      break;
    }
    case FEED_BANDS: {
      if (ts && d.bands.ts > ts) break;
      BandsData b;
      b.ts = ts;
      parseBands(o, b);
      d.bands = b;
      break;
    }
    case FEED_SPACE: {
      if (ts && d.space.ts > ts) break;
      SpaceData s;
      s.ts = ts;
      parseSpace(o, s);
      d.space = s;
      break;
    }
    default: err = "unknown feed"; return false;
  }
  return true;
}

// ---------------------------------------------------------------- status
std::string feedsStatusJson(const Settings &s, const DataStore &d, int64_t now) {
  JsonDocument doc;
  JsonObject root = doc.to<JsonObject>();
  for (int i = 0; i < FEED_COUNT; i++) {
    const FeedId id = (FeedId)i;
    const FeedState &f = d.feed[i];
    JsonObject o = root[feedName(id)].to<JsonObject>();
    o["ok"] = f.ok;
    const int64_t age = dataAgeS(d, id, now);
    if (age >= 0) o["ageS"] = age;
    else o["ageS"] = nullptr;
    o["stale"] = f.stale;
    if (!feedEnabled(id, s)) o["err"] = id == FEED_ALERTS && s.haveLocation ? "turned off" : "no location set";
    else o["err"] = f.err;
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}

// ---------------------------------------------------------------- scheduling
bool FeedRunner::due(const Settings &s, DataStore &d, uint32_t nowMs, FeedRequest &out) {
  for (int i = 0; i < FEED_COUNT; i++) {
    const FeedId id = (FeedId)i;
    FeedState &f = d.feed[i];
    char path[sizeof out.path];
    if (!feedPath(id, s, path, sizeof path)) {
      if (id == FEED_ALERTS && d.alerts.n) d.alerts = AlertsData();   // turned off: no alert lingers
      f.path[0] = 0;
      continue;
    }
    const bool changed = strcmp(path, f.path) != 0;
    if (!changed && f.scheduled && (int32_t)(nowMs - f.nextMs) < 0) continue;
    out.id = id;
    snprintf(out.path, sizeof out.path, "%s", path);
    out.siUnits = s.units == Units::Si;
    snprintf(f.path, sizeof f.path, "%s", path);
    return true;
  }
  return false;
}

bool FeedRunner::complete(DataStore &d, const FeedRequest &req, int status, const char *body, size_t len,
                          uint32_t nowMs, int64_t epoch, bool pendingVerify) {
  FeedState &f = d.feed[req.id];
  std::string err;
  bool good = false;
  int pollS = 0;
  bool stale = false;
  if (status >= 200 && status < 300) {
    good = parseFeed(req.id, body, len, d, req.siUnits, pollS, stale, err);
  } else if (status <= 0) {
    err = "no connection to the relay";
  } else {
    char b[48];
    snprintf(b, sizeof b, "relay answered %d", status);
    err = b;
  }
  f.scheduled = true;
  lastGood_ = good;
  if (good) {
    anyGood_ = true;
    f.ok = true;
    f.stale = stale;
    f.fails = 0;
    f.backoffS = 0;
    f.lastErr = 0;
    f.err[0] = 0;
    if (epochPlausible(epoch)) f.lastOkEpoch = epoch;
    else if (!f.lastOkEpoch) f.lastOkEpoch = 1;   // data present, age unknown until the clock is set
    uint32_t p = pollS > 0 ? (uint32_t)pollS : feedDefaultPollS(req.id);
    if (p < feedMinPollS(req.id)) p = feedMinPollS(req.id);
    if (p > FEED_MAX_POLL_S) p = FEED_MAX_POLL_S;
    f.nextMs = nowMs + p * 1000;
  } else {
    f.ok = false;
    f.fails++;
    f.lastErr = status;
    snprintf(f.err, sizeof f.err, "%s", err.c_str());
    f.backoffS = pollBackoffSeconds(f.fails, pendingVerify);
    f.nextMs = nowMs + f.backoffS * 1000;
  }
  return good;
}

void FeedRunner::networkUp(DataStore &d) {
  for (FeedState &f : d.feed) {
    f.scheduled = false;
    f.fails = 0;
    f.backoffS = 0;
  }
}
