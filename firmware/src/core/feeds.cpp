#include "feeds.h"

#include <ArduinoJson.h>
#include "json_alloc.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <initializer_list>
#include <vector>

#include "ota_policy.h"
#include "settings.h"

const char *const BAND_NAMES[BAND_ROWS] = {"80-40", "30-20", "17-15", "12-10"};

const char *feedName(FeedId id) {
  switch (id) {
    case FEED_WX: return "wx";
    case FEED_ALERTS: return "alerts";
    case FEED_BANDS: return "bands";
    case FEED_SPACE: return "space";
    case FEED_POTA: return "pota";
    case FEED_DX: return "dx";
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
    case FEED_POTA:
    case FEED_DX: return 15 * 60;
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
    case FEED_POTA:
    case FEED_DX: return 60;   // the relay's TTL: polling faster only re-reads its cache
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
    case FEED_POTA:
    case FEED_DX: return 60;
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
    case FEED_POTA: return d.pota.ts;
    case FEED_DX: return d.dx.ts;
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
  if (code == 0 || code == 1) return day ? "clear" : "clear_night";
  if (code == 2) return day ? "partly" : "partly_night";
  if (code == 45 || code == 48) return "fog";
  if (code >= 51 && code <= 57) return "drizzle";
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return "rain";
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "snow";
  if (code >= 95 && code <= 99) return "thunder";
  return "cloudy";   // 3 overcast, and anything unknown
}

const char *wmoForecastKind(int code) { return wmoKind(code, true); }

bool feedEnabled(FeedId id, const Settings &s) {
  switch (id) {
    case FEED_WX: return s.haveLocation;
    case FEED_ALERTS: return s.haveLocation && s.nwsAlerts;
    case FEED_BANDS:
    case FEED_SPACE: return true;
    case FEED_POTA:
    case FEED_DX: {
      const bool on = id == FEED_POTA ? s.potaEnabled : s.dxEnabled;
      // no band or no mode picked: nothing could be shown
      return on && !s.spotBands.empty() && (s.spotModeCw || s.spotModeSsb || s.spotModeData);
    }
    default: break;
  }
  return false;
}

int freshSpots(const DataStore &d, const Settings &s, SpotKind k, int64_t now, const Spot *out[SPOTS_MAX]) {
  const FeedId id = spotFeed(k);
  if (!feedEnabled(id, s) || !dataFresh(d, id, now)) return 0;
  return orderedSpots(k, spotList(d, k), s, now, out);
}

// Appends "&name=a,b,c" (deduplicated, at most `max` items; nothing when empty).
static void appendList(std::string &q, const char *name, std::initializer_list<const std::vector<std::string> *> lists,
                       size_t max) {
  std::vector<std::string> items;
  for (const std::vector<std::string> *l : lists)
    for (const std::string &v : *l)
      if (!v.empty() && items.size() < max && std::find(items.begin(), items.end(), v) == items.end()) items.push_back(v);
  if (items.empty()) return;
  q += "&";
  q += name;
  q += "=";
  for (size_t i = 0; i < items.size(); i++) q += (i ? "," : "") + items[i];
}

static void spotPath(FeedId id, const Settings &s, std::string &q) {
  q = id == FEED_POTA ? "/v1/pota?bands=" : "/v1/dx?bands=";
  for (size_t i = 0; i < s.spotBands.size(); i++) q += (i ? "," : "") + std::to_string(s.spotBands[i]);
  q += "&modes=";
  bool first = true;
  const struct {
    bool on;
    const char *word;
  } modes[] = {{s.spotModeCw, "CW"}, {s.spotModeSsb, "SSB"}, {s.spotModeData, "DATA"}};
  for (const auto &m : modes)
    if (m.on) {
      q += first ? "" : ",";
      q += m.word;
      first = false;
    }
  if (id == FEED_POTA) {
    q += s.hideRbn ? "&rbn=0" : "&rbn=1";
    appendList(q, "calls", {&s.potaWatch, &s.watchCalls}, 30);   // parks, then the stations; the relay takes 30
  } else {
    appendList(q, "calls", {&s.watchCalls}, 30);
    appendList(q, "pfx", {&s.dxWatchDxcc}, 30);
  }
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
    case FEED_POTA:
    case FEED_DX: {
      std::string q;
      spotPath(id, s, q);
      if (q.size() + 1 > n) return false;
      memcpy(out, q.c_str(), q.size() + 1);
      break;
    }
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
    cu.haveFeels = num(c["feels"], cu.feels);
    cu.haveRh = num(c["rh"], cu.rh);
    cu.haveWind = num(c["wind"], cu.wind);
    cu.haveGust = num(c["gust"], cu.gust);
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
  JsonObjectConst hr = o["hourly"];   // optional: absent from older relays
  const int64_t t0 = epochOr(hr["t0"]);
  if (t0 > 0) {
    for (JsonVariantConst v : hr["cloud"].as<JsonArrayConst>()) {
      if (w.nHourly >= WX_HOURLY) break;
      const int x = intOr(v, -1);
      w.hourly[w.nHourly++] = (int8_t)(x < 0 ? -1 : x > 100 ? 100 : x);
    }
    if (w.nHourly) w.hourlyT0 = t0;
  }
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

static uint32_t khz10(JsonVariantConst v) {
  float f;
  if (!num(v, f) || f <= 0 || f > 1e7f) return 0;
  return (uint32_t)lroundf(f * 10.0f);
}

static void parseSpots(JsonObjectConst o, SpotList &l, bool pota) {
  for (JsonVariantConst e : o["spots"].as<JsonArrayConst>()) {
    if (l.n >= SPOTS_MAX) break;
    if (!e.is<JsonObjectConst>()) continue;
    const char *call = e["call"] | "";
    const uint32_t f = khz10(e["freqKhz"]);
    const int64_t t = epochOr(e["time"]);
    if (!*call || !f || t <= 0) continue;
    Spot &s = l.s[l.n++];
    s = Spot();
    copyUpper(s.call, sizeof s.call, call);
    s.freqKhz10 = f;
    s.time = t;
    copyUpper(s.mode, sizeof s.mode, e["mode"] | "");
    s.relayWatch = e["watch"] | false;
    if (pota) {
      copyUpper(s.ref, sizeof s.ref, e["ref"] | "");
      copyUpper(s.tag, sizeof s.tag, e["st"] | "");
    } else {
      copyUpper(s.tag, sizeof s.tag, e["band"] | "");
      countryShort(e["country"] | "", s.country, sizeof s.country);
      const int dx = intOr(e["dxcc"], 0);
      s.dxcc = (uint16_t)(dx > 0 && dx < 65536 ? dx : 0);
    }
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
  JsonDocument doc(jsonAllocator());
  // Spot replies (about 3-4 KB) are read through a filter: park names, comments, spotters and the like are skipped,
  // so the document stays small on the fetch task's heap next to the TLS buffers.
  const bool spots = id == FEED_POTA || id == FEED_DX;
  JsonDocument filter(jsonAllocator());
  if (spots) {
    for (const char *k : {"v", "ts", "poll", "stale"}) filter[k] = true;
    JsonObject f = filter["spots"].add<JsonObject>();
    for (const char *k : {"call", "freqKhz", "time", "mode", "watch", "ref", "st", "band", "country", "dxcc"}) f[k] = true;
  }
  if (!body || (spots ? deserializeJson(doc, body, len, DeserializationOption::Filter(filter))
                      : deserializeJson(doc, body, len)) ||
      !doc.is<JsonObject>()) {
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
    case FEED_POTA:
    case FEED_DX: {
      SpotList &dst = id == FEED_POTA ? d.pota : d.dx;
      if (ts && dst.ts > ts) break;
      dst.ts = ts;   // parsed in place: a SpotList is ~1.6 KB, no second copy on the fetch task's stack
      dst.n = 0;
      parseSpots(o, dst, id == FEED_POTA);
      break;
    }
    default: err = "unknown feed"; return false;
  }
  return true;
}

// ---------------------------------------------------------------- status
std::string feedsStatusJson(const Settings &s, const DataStore &d, int64_t now) {
  JsonDocument doc(jsonAllocator());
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
    const bool spots = id == FEED_POTA || id == FEED_DX;
    if (spots) {   // listed by the relay / fresh enough to show (spots.maxSpotAgeMin)
      const SpotKind k = id == FEED_POTA ? SpotKind::Pota : SpotKind::Dx;
      const Spot *fresh[SPOTS_MAX];
      o["spots"] = spotList(d, k).n;
      o["fresh"] = freshSpots(d, s, k, now, fresh);
    }
    if (!feedEnabled(id, s)) {
      if (spots) o["err"] = (id == FEED_POTA ? s.potaEnabled : s.dxEnabled) ? "no band or mode picked" : "turned off";
      else o["err"] = id == FEED_ALERTS && s.haveLocation ? "turned off" : "no location set";
    } else {
      o["err"] = f.err;
    }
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
    if (!feedPath(id, s, out.path, sizeof out.path)) {
      if (id == FEED_ALERTS && d.alerts.n) d.alerts = AlertsData();   // turned off: no alert lingers ...
      if (id == FEED_POTA) d.pota.n = 0;                               // ... and no spot
      if (id == FEED_DX) d.dx.n = 0;
      f.havePath = false;
      continue;
    }
    uint32_t h = 2166136261u;   // FNV-1a of the path
    for (const char *p = out.path; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    const bool changed = !f.havePath || h != f.pathHash;
    if (!changed && f.scheduled && (int32_t)(nowMs - f.nextMs) < 0) continue;
    out.id = id;
    out.siUnits = s.units == Units::Si;
    f.pathHash = h;
    f.havePath = true;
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
