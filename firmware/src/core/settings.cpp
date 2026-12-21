#include "settings.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "astro.h"
#include "brightness.h"
#include "colors.h"
#include "config.h"
#include "minire.h"
#include "schema_gen.h"
#include "screens/registry.h"

// Top-level sections (ARCHITECTURE section 3), in file order. Sections without schema keys yet (later phases) are
// kept as objects so the file shape never needs a breaking change.
static const char *const SECTIONS[] = {"station", "location", "screens",  "wsjtx",  "logbook",  "spots", "nets",
                                       "contests", "events",   "display",  "alerts", "messages", "system"};

uint32_t themeColor(Theme t) {
  switch (t) {
    case Theme::Green: return COLOR_GREEN;
    case Theme::White: return COLOR_WHITE;
    case Theme::Amber: break;
  }
  return COLOR_AMBER;
}

bool silentHoursAt(const Settings &s, bool haveTime, int64_t epoch) {
  if (!haveTime) return false;
  const LocalTime t = tzLocal(s.tzRule, epoch);
  return inTimeWindow(t.hour * 60 + t.minute, s.silentStartMin, s.silentEndMin);
}

const ScreenCfg *Settings::screen(const char *id) const {
  for (const ScreenCfg &c : screens)
    if (c.id == id) return &c;
  return nullptr;
}

// ---------------------------------------------------------------- helpers
static std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
static std::string fmt(const char *f, ...) {
  char buf[200];
  va_list ap;
  va_start(ap, f);
  vsnprintf(buf, sizeof buf, f, ap);
  va_end(ap);
  return buf;
}

static size_t utf8Len(const char *s) {   // code points (the setup page counts characters, not bytes)
  size_t n = 0;
  for (; *s; s++)
    if (((unsigned char)*s & 0xC0) != 0x80) n++;
  return n;
}

static bool isSecret(const char *section, const char *key) {
  if (!strcmp(section, "logbook") && !strcmp(key, "qrzKey")) return true;   // ARCHITECTURE section 3
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++)
    if (SCHEMA_KEYS[i].type == SType::Secret && !strcmp(SCHEMA_KEYS[i].section, section) &&
        !strcmp(SCHEMA_KEYS[i].key, key))
      return true;
  return false;
}

static const SchemaKey *screenKey(const char *name) {
  for (size_t i = 0; i < SCREEN_KEY_COUNT; i++)
    if (!strcmp(SCREEN_KEYS[i].key, name)) return &SCREEN_KEYS[i];
  return nullptr;
}

// containsKey() is deprecated in ArduinoJson 7: a present-but-null value still counts as present here.
static bool hasKey(JsonObjectConst o, const char *key) {
  for (JsonPairConst kv : o)
    if (!strcmp(kv.key().c_str(), key)) return true;
  return false;
}

static bool isInt(JsonVariantConst v) { return v.is<int>() && !v.is<bool>(); }

static void upperInPlace(std::string &s) {
  for (char &c : s)
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
}
static void lowerInPlace(std::string &s) {
  for (char &c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
}

static bool isCallsign(const std::string &s, int maxLen) {
  if (s.size() < 3 || (maxLen > 0 && (int)s.size() > maxLen)) return false;
  for (char c : s)
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/')) return false;
  return true;
}

// "2026-12-19T14:00Z" (UTC, minute precision) -> true when it is a real date and time.
static bool parseUtcDateTime(const char *s) {
  if (!s || strlen(s) != 17 || s[10] != 'T' || s[16] != 'Z') return false;
  char date[11];
  memcpy(date, s, 10);
  date[10] = 0;
  int y, m, d;
  if (!parseDate(date, y, m, d) || y > 2999) return false;
  char hm[6];
  memcpy(hm, s + 11, 5);
  hm[5] = 0;
  return parseHHMM(hm) >= 0;
}

static bool validateValue(const SchemaKey &k, JsonVariant v, std::string &msg);

// A table row: every column is checked with the column's own rules; unknown keys are dropped.
static bool validateRow(const SchemaKey &t, JsonVariant row, int n, std::string &msg) {
  if (!row.is<JsonObject>()) return msg = fmt("%s: row %d must be a group of values.", t.label, n), false;
  JsonObject o = row.as<JsonObject>();
  for (int c = 0; c < t.colCount; c++) {
    const SchemaKey &col = COLUMN_KEYS[t.colFirst + c];
    if (!hasKey(o, col.key)) {
      JsonDocument d(jsonAllocator());
      deserializeJson(d, col.defaultJson);
      o[col.key] = d.as<JsonVariantConst>();
    }
    std::string m;
    if (!validateValue(col, o[col.key], m)) return msg = fmt("%s, row %d: %s", t.label, n, m.c_str()), false;
    if (col.afterKey) {   // a later date/time than another column (ISO strings sort in time order)
      const char *a = o[col.afterKey] | "", *b = o[col.key] | "";
      if (strcmp(b, a) <= 0) {
        const char *other = col.afterKey;
        for (int j = 0; j < t.colCount; j++)
          if (!strcmp(COLUMN_KEYS[t.colFirst + j].key, col.afterKey)) other = COLUMN_KEYS[t.colFirst + j].label;
        return msg = fmt("%s, row %d: %s must be after %s.", t.label, n, col.label, other), false;
      }
    }
  }
  std::vector<std::string> extra;
  for (JsonPair kv : o) {
    bool known = false;
    for (int c = 0; c < t.colCount; c++) known = known || !strcmp(COLUMN_KEYS[t.colFirst + c].key, kv.key().c_str());
    if (!known) extra.push_back(kv.key().c_str());
  }
  for (const std::string &e : extra) o.remove(e);
  return true;
}

// Validates (and normalises in place: case, cap) one value. Returns false with a plain-English message.
static bool validateValue(const SchemaKey &k, JsonVariant v, std::string &msg) {
  const char *label = k.label;
  switch (k.type) {
    case SType::String:
    case SType::Secret: {
      if (!v.is<const char *>()) return msg = fmt("%s must be text.", label), false;
      std::string s = v.as<const char *>();
      if (k.upper) upperInPlace(s);
      if (k.lower) lowerInPlace(s);
      const size_t n = utf8Len(s.c_str());
      if (k.minLen == 1 && n == 0) return msg = fmt("%s cannot be empty.", label), false;
      if (k.minLen >= 0 && (int)n < k.minLen) return msg = fmt("%s must be at least %d characters.", label, k.minLen), false;
      if (k.maxLen >= 0 && (int)n > k.maxLen) return msg = fmt("%s can be at most %d characters.", label, k.maxLen), false;
      if (k.pattern && !minireMatch(k.pattern, s.c_str()))
        return msg = fmt("%s has characters or a format that is not allowed here.", label), false;
      if (k.upper || k.lower) v.set(s.c_str());
      return true;
    }
    case SType::Bool:
      if (!v.is<bool>()) return msg = fmt("%s must be on or off.", label), false;
      return true;
    case SType::Int: {
      if (!isInt(v)) return msg = fmt("%s must be a whole number.", label), false;
      long x = v.as<long>();
      if ((k.hasMin && x < k.min) || (k.hasMax && x > k.max))
        return msg = fmt("%s must be from %ld to %ld.", label, (long)k.min, (long)k.max), false;
      if (k.cap > 0 && x > k.cap) v.set((long)k.cap);   // hardware ceiling: clamped silently
      return true;
    }
    case SType::Enum: {
      if (v.is<const char *>()) {
        const char *s = v.as<const char *>();
        for (uint8_t i = 0; i < k.enumCount; i++)
          if (!strcmp(s, k.enumValues[i])) return true;
      }
      return msg = fmt("%s: pick one of the choices in the list.", label), false;
    }
    case SType::Date: {
      int y, m, d;
      if (!v.is<const char *>() || !parseDate(v.as<const char *>(), y, m, d))
        return msg = fmt("%s: pick a real date, like 1969-01-01.", label), false;
      return true;
    }
    case SType::Time:
      if (!v.is<const char *>() || parseHHMM(v.as<const char *>()) < 0)
        return msg = fmt("%s: use a time like 22:00.", label), false;
      return true;
    case SType::UtcDateTime:
      if (!v.is<const char *>() || !parseUtcDateTime(v.as<const char *>()))
        return msg = fmt("%s: use a UTC date and time like 2026-12-19T14:00Z.", label), false;
      return true;
    case SType::Multi: {
      if (!v.is<JsonArray>()) return msg = fmt("%s must be a list.", label), false;
      std::vector<std::string> keep;
      for (JsonVariant item : v.as<JsonArray>()) {
        bool ok = false;
        if (item.is<const char *>())
          for (uint8_t i = 0; i < k.enumCount; i++) ok = ok || !strcmp(item.as<const char *>(), k.enumValues[i]);
        if (!ok) return msg = fmt("%s: pick only from the choices shown.", label), false;
        if (std::find(keep.begin(), keep.end(), item.as<const char *>()) == keep.end()) keep.push_back(item.as<const char *>());
      }
      if (keep.size() != v.as<JsonArray>().size()) {   // drop repeats
        JsonArray a = v.to<JsonArray>();
        for (const std::string &x : keep) a.add(x);
      }
      return true;
    }
    case SType::Table: {
      if (!v.is<JsonArray>()) return msg = fmt("%s must be a list.", label), false;
      JsonArray a = v.as<JsonArray>();
      if (k.maxItems >= 0 && (int)a.size() > k.maxItems)
        return msg = fmt("%s: no more than %d entries.", label, k.maxItems), false;
      int n = 0;
      for (JsonVariant row : a)
        if (!validateRow(k, row, ++n, msg)) return false;
      return true;
    }
    case SType::Calls:
    case SType::Strings: {
      if (!v.is<JsonArray>()) return msg = fmt("%s must be a list.", label), false;
      JsonArray a = v.as<JsonArray>();
      if (k.maxItems >= 0 && (int)a.size() > k.maxItems)
        return msg = fmt("%s: no more than %d entries.", label, k.maxItems), false;
      int i = 0;
      for (JsonVariant item : a) {
        i++;
        if (!item.is<const char *>()) return msg = fmt("%s: entry %d must be text.", label, i), false;
        std::string s = item.as<const char *>();
        if (k.type == SType::Calls) {
          upperInPlace(s);
          if (!isCallsign(s, k.itemMaxLen))
            return msg = fmt("%s: \"%s\" is not a call sign (3 to %d letters, numbers or /).", label, s.c_str(),
                             k.itemMaxLen > 0 ? k.itemMaxLen : 10),
                   false;
          item.set(s.c_str());
        } else {
          // strings: optional per-entry case and pattern (wsjtx.watchDxcc, watchGrids)
          if (k.upper) upperInPlace(s);
          if (k.lower) lowerInPlace(s);
          if (k.itemMaxLen >= 0 && (int)utf8Len(s.c_str()) > k.itemMaxLen)
            return msg = fmt("%s: entry %d is longer than %d characters.", label, i, k.itemMaxLen), false;
          if (k.pattern && !minireMatch(k.pattern, s.c_str()))
            return msg = fmt("%s: \"%s\" is not in the right form.", label, s.c_str()), false;
          if (k.upper || k.lower) item.set(s.c_str());
        }
      }
      return true;
    }
  }
  return msg = fmt("%s: unsupported setting type.", label), false;
}

// ---------------------------------------------------------------- defaults
static void defaultScreenEntry(JsonObject e, const ScreenDef &d, int order) {
  e["id"] = d.id;
  e["enabled"] = screenEnabledByDefault(d.id);
  e["order"] = order;
  e["dwell"] = d.defaultDwellS;
  e["options"].to<JsonObject>();
}

void settingsDefaults(JsonDocument &out) {
  out.clear();
  JsonObject root = out.to<JsonObject>();
  root["v"] = SETTINGS_VERSION;
  for (const char *sec : SECTIONS) {
    if (!strcmp(sec, "screens")) {
      JsonArray a = root[sec].to<JsonArray>();
      size_t n;
      const ScreenDef *const *all = allScreens(n);
      for (size_t i = 0; i < n; i++) defaultScreenEntry(a.add<JsonObject>(), *all[i], (int)i);
    } else {
      root[sec].to<JsonObject>();
    }
  }
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++) {
    const SchemaKey &k = SCHEMA_KEYS[i];
    JsonDocument d(jsonAllocator());
    deserializeJson(d, k.defaultJson);
    if (!root[k.section].is<JsonObject>()) root[k.section].to<JsonObject>();
    root[k.section][k.key] = d.as<JsonVariantConst>();
  }
  // ARCHITECTURE: updateChannel defaults to the build's channel (dev/demo = beta, gift = stable).
  if (root["system"]["updateChannel"].is<const char *>()) root["system"]["updateChannel"] = SB_CHANNEL;
}

static const JsonDocument &defaultsDoc() {
  static JsonDocument d(jsonAllocator());
  static bool built = false;
  if (!built) {
    settingsDefaults(d);
    built = true;
  }
  return d;
}

// ---------------------------------------------------------------- migrations
// v0 = files written before the version field existed (none shipped): nothing to change, only stamp v.
static void migrateV0(JsonObject) {}

// alerts.chimeNightMute (v1, a switch: on = no chimes in the quiet hours) became display.quietAlerts (v2): off ->
// "chime", on -> "show". A display.quietAlerts already present wins. Also run on every POST / restore, so a backup
// file from a v1 board restores the same choice.
static void foldChimeNightMute(JsonObject root) {
  JsonObject al = root["alerts"];
  if (al.isNull() || !hasKey(al, "chimeNightMute")) return;
  const bool mute = !al["chimeNightMute"].is<bool>() || al["chimeNightMute"].as<bool>();
  al.remove("chimeNightMute");
  if (!root["display"].is<JsonObject>()) root["display"].to<JsonObject>();
  JsonObject dp = root["display"];
  if (!hasKey(dp, "quietAlerts")) dp["quietAlerts"] = mute ? "show" : "chime";
}
static void migrateV1(JsonObject root) { foldChimeNightMute(root); }
// v2 -> v3: the scroll speed scale went from 1-10 to 1-5 (20 px/s at most); at most 5 own messages.
static void migrateV2(JsonObject root) {
  JsonObject dp = root["display"];
  if (dp.isNull()) return;
  if (isInt(dp["scrollSpeed"])) {
    const int v = dp["scrollSpeed"].as<int>();
    if (v >= 1 && v <= 10) dp["scrollSpeed"] = (v + 1) / 2;
  }
  JsonArray t = dp["customText"];
  while (!t.isNull() && t.size() > 5) t.remove(t.size() - 1);
}
// v3 -> v4: the quiet hours (night brightness, clock only, display.quietAlerts) are gone: brightness follows the sun
// and the rotation runs all night. Their times become the silent hours for chimes (alerts.silentStart / silentEnd).
// quietAlerts "chime" (chimes at night) = silent hours off (end = start); "show" / "mute" = silent hours on. Keys
// already in alerts win. Also run on every POST / restore (a v3 backup or an old page), with `cur` = the settings in
// use, so an old file restores the same choice.
static void foldQuietHours(JsonObject root, JsonObjectConst cur) {
  JsonObject dp = root["display"];
  if (dp.isNull() || !(hasKey(dp, "quietStart") || hasKey(dp, "quietEnd") || hasKey(dp, "quietAlerts"))) return;
  if (!root["alerts"].is<JsonObject>()) root["alerts"].to<JsonObject>();
  JsonObject al = root["alerts"];
  const bool haveStart = hasKey(al, "silentStart"), haveEnd = hasKey(al, "silentEnd");
  if (!haveStart && dp["quietStart"].is<const char *>()) al["silentStart"] = dp["quietStart"].as<const char *>();
  if (!haveEnd && dp["quietEnd"].is<const char *>()) al["silentEnd"] = dp["quietEnd"].as<const char *>();
  const char *qa = dp["quietAlerts"] | "";
  if (!strcmp(qa, "chime") && !haveEnd) {   // chimes all night: silent hours off
    const std::string start = al["silentStart"] | (cur["alerts"]["silentStart"] | "22:00");
    al["silentStart"] = start;
    al["silentEnd"] = start;
  }
  dp.remove("quietStart");
  dp.remove("quietEnd");
  dp.remove("quietAlerts");
}
static void migrateV3(JsonObject root) { foldQuietHours(root, root); }
// v4 -> v5: one call list. spots.dxWatchCalls and the call entries of spots.potaWatch join wsjtx.watchCalls
// ("Stations to watch": decodes, DX spots and POTA activators), in that order, without duplicates, at most 30 (the
// relay's limit); spots.potaWatch keeps the park references. Also run on every POST / restore (an old backup or
// page), with `cur` = the settings in use when the input has no wsjtx.watchCalls.
static void foldWatchLists(JsonObject root, JsonObjectConst cur) {
  JsonObject sp = root["spots"];
  if (sp.isNull()) return;
  const bool haveDx = hasKey(sp, "dxWatchCalls");
  bool potaCalls = false;
  for (JsonVariantConst e : sp["potaWatch"].as<JsonArrayConst>())
    potaCalls |= e.is<const char *>() && !strchr(e.as<const char *>(), '-');
  if (!haveDx && !potaCalls) return;
  std::vector<std::string> calls;
  auto add = [&](JsonVariantConst e) {
    if (!e.is<const char *>()) return;
    std::string c = e.as<const char *>();
    for (char &ch : c) ch = (char)toupper((unsigned char)ch);
    if (c.empty() || std::find(calls.begin(), calls.end(), c) != calls.end() || calls.size() >= 30) return;
    calls.push_back(c);
  };
  JsonVariantConst base = root["wsjtx"]["watchCalls"];
  if (base.isNull()) base = cur["wsjtx"]["watchCalls"];
  for (JsonVariantConst e : base.as<JsonArrayConst>()) add(e);
  for (JsonVariantConst e : sp["dxWatchCalls"].as<JsonArrayConst>()) add(e);
  JsonDocument keep;
  JsonArray kept = keep.to<JsonArray>();
  for (JsonVariantConst e : sp["potaWatch"].as<JsonArrayConst>()) {
    if (e.is<const char *>() && !strchr(e.as<const char *>(), '-')) add(e);
    else kept.add(e);
  }
  if (potaCalls) sp["potaWatch"].set(kept);
  sp.remove("dxWatchCalls");
  if (!root["wsjtx"].is<JsonObject>()) root["wsjtx"].to<JsonObject>();
  JsonArray out = root["wsjtx"]["watchCalls"].to<JsonArray>();
  for (const std::string &c : calls) out.add(c);
}
static void migrateV4(JsonObject root) { foldWatchLists(root, root); }
static const SettingsMigration MIGRATIONS[] = {{0, migrateV0}, {1, migrateV1}, {2, migrateV2}, {3, migrateV3},
                                               {4, migrateV4}};

bool migrateSettings(JsonDocument &doc, const SettingsMigration *steps, size_t n, int current) {
  JsonObject root = doc.as<JsonObject>();
  int v = isInt(root["v"]) ? root["v"].as<int>() : 0;
  if (v >= current) return false;   // current, or newer firmware's file: keep what we do not understand
  bool ran = false;
  while (v < current) {
    for (size_t i = 0; i < n; i++)
      if (steps[i].from == v) {
        steps[i].run(root);
        ran = true;
      }
    v++;
  }
  root["v"] = current;
  (void)ran;
  return true;   // the version stamp itself changed the document
}

// ---------------------------------------------------------------- normalisation
static JsonVariantConst fallbackFor(const JsonDocument &fallback, const char *section, const char *key) {
  JsonVariantConst v = fallback[section][key];
  if (!v.isNull()) return v;
  return defaultsDoc()[section][key];
}

static JsonVariantConst fallbackScreen(const JsonDocument &fallback, const char *id) {
  for (JsonVariantConst e : fallback["screens"].as<JsonArrayConst>())
    if (e["id"].is<const char *>() && !strcmp(e["id"].as<const char *>(), id)) return e;
  for (JsonVariantConst e : defaultsDoc()["screens"].as<JsonArrayConst>())
    if (!strcmp(e["id"].as<const char *>(), id)) return e;
  return JsonVariantConst();
}

static void normalizeScreens(JsonObject root, const JsonDocument &fallback, SettingsErrors &errs) {
  if (!root["screens"].is<JsonArray>()) {
    if (hasKey(root, "screens")) errs.push_back({"screens", "Screens must be a list."});   // missing = silent default
    root["screens"] = fallback["screens"].is<JsonArrayConst>() ? fallback["screens"] : defaultsDoc()["screens"];
  }
  const SchemaKey *kEnabled = screenKey("enabled");
  const SchemaKey *kDwell = screenKey("dwell");
  JsonDocument outDoc(jsonAllocator());
  JsonArray out = outDoc.to<JsonArray>();
  std::vector<std::string> seen;
  int i = -1;
  for (JsonVariant item : root["screens"].as<JsonArray>()) {
    i++;
    const std::string p = "screens[" + std::to_string(i) + "]";
    if (!item.is<JsonObject>() || !item["id"].is<const char *>() || !*item["id"].as<const char *>() ||
        strlen(item["id"].as<const char *>()) > 32) {
      errs.push_back({p + ".id", "Each screen needs a name (id)."});
      continue;
    }
    const std::string id = item["id"].as<const char *>();
    if (std::find(seen.begin(), seen.end(), id) != seen.end()) {
      errs.push_back({p + ".id", "Screen \"" + id + "\" is listed twice."});
      continue;
    }
    seen.push_back(id);
    JsonVariantConst fb = fallbackScreen(fallback, id.c_str());
    const std::string who = "Screen \"" + id + "\": ";
    std::string msg;
    // enabled
    if (kEnabled ? !validateValue(*kEnabled, item["enabled"], msg) : !item["enabled"].is<bool>()) {
      if (hasKey(item.as<JsonObjectConst>(), "enabled")) errs.push_back({p + ".enabled", who + (kEnabled ? msg : "must be on or off.")});
      item["enabled"] = fb.isNull() ? screenEnabledByDefault(id.c_str()) : fb["enabled"].as<bool>();
    }
    // dwell
    msg.clear();
    if (kDwell ? !validateValue(*kDwell, item["dwell"], msg) : !(isInt(item["dwell"]) && item["dwell"].as<int>() >= 3 && item["dwell"].as<int>() <= 120)) {
      if (hasKey(item.as<JsonObjectConst>(), "dwell")) errs.push_back({p + ".dwell", who + (kDwell ? msg : "seconds must be from 3 to 120.")});
      const ScreenDef *d = findScreen(id.c_str());
      item["dwell"] = fb.isNull() ? (d ? d->defaultDwellS : 8) : fb["dwell"].as<int>();
    }
    // order
    if (!isInt(item["order"])) {
      if (hasKey(item.as<JsonObjectConst>(), "order")) errs.push_back({p + ".order", who + "the order must be a whole number."});
      item["order"] = fb.isNull() ? i : fb["order"].as<int>();
    }
    // options
    if (!item["options"].is<JsonObject>()) {
      if (hasKey(item.as<JsonObjectConst>(), "options")) errs.push_back({p + ".options", who + "options must be a group of settings."});
      if (fb["options"].is<JsonObjectConst>()) item["options"] = fb["options"];
      else item["options"].to<JsonObject>();
    }
    out.add(item);
  }
  // every registered screen exactly once
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  for (size_t k = 0; k < n; k++) {
    if (std::find(seen.begin(), seen.end(), all[k]->id) != seen.end()) continue;
    int maxOrder = -1;
    for (JsonVariant e : out) maxOrder = std::max(maxOrder, e["order"].as<int>());
    JsonVariantConst fb = fallbackScreen(fallback, all[k]->id);
    JsonObject e = out.add<JsonObject>();
    defaultScreenEntry(e, *all[k], maxOrder + 1);
    if (!fb.isNull()) {   // a partial list keeps this screen's previous settings
      e["enabled"] = fb["enabled"].as<bool>();
      e["dwell"] = fb["dwell"].as<int>();
    }
  }
  // stable sort by order (the setup page lists them this way)
  std::vector<JsonVariant> rows;
  for (JsonVariant e : out) rows.push_back(e);
  std::stable_sort(rows.begin(), rows.end(),
                   [](JsonVariant a, JsonVariant b) { return a["order"].as<int>() < b["order"].as<int>(); });
  JsonArray dst = root["screens"].to<JsonArray>();
  for (JsonVariant e : rows) dst.add(e);
}

void normalizeSettings(JsonDocument &cand, const JsonDocument &fallback, SettingsErrors &errs) {
  if (!cand.is<JsonObject>()) {
    errs.push_back({"", "Settings must be a JSON object."});
    cand.set(fallback);
  }
  JsonObject root = cand.as<JsonObject>();
  for (const char *sec : SECTIONS) {
    const bool isScreens = !strcmp(sec, "screens");
    if (!hasKey(root, sec)) continue;   // filled below (screens) / by the key loop
    if (isScreens ? root[sec].is<JsonArray>() : root[sec].is<JsonObject>()) continue;
    if (!isScreens) {
      errs.push_back({sec, std::string("The ") + sec + " settings must be a group of settings."});
      root[sec] = fallback[sec].is<JsonObjectConst>() ? fallback[sec] : defaultsDoc()[sec];
    }
  }
  for (const char *sec : SECTIONS)
    if (strcmp(sec, "screens") && !root[sec].is<JsonObject>()) root[sec].to<JsonObject>();

  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++) {
    const SchemaKey &k = SCHEMA_KEYS[i];
    JsonObject sec = root[k.section].as<JsonObject>();
    if (!hasKey(sec, k.key)) {   // missing: default / previous value, silently
      sec[k.key] = fallbackFor(fallback, k.section, k.key);
      continue;
    }
    std::string msg;
    if (!validateValue(k, sec[k.key], msg)) {
      errs.push_back({std::string(k.section) + "." + k.key, msg});
      sec[k.key] = fallbackFor(fallback, k.section, k.key);
    }
  }
  // cross-key limits (maxKey): e.g. night brightness may not exceed day brightness
  for (size_t i = 0; i < SCHEMA_KEY_COUNT; i++) {
    const SchemaKey &k = SCHEMA_KEYS[i];
    if (!k.maxKey || k.type != SType::Int) continue;
    JsonObject sec = root[k.section].as<JsonObject>();
    const long lim = sec[k.maxKey].as<long>();
    if (sec[k.key].as<long>() <= lim) continue;
    const SchemaKey *other = nullptr;
    for (size_t j = 0; j < SCHEMA_KEY_COUNT; j++)
      if (!strcmp(SCHEMA_KEYS[j].section, k.section) && !strcmp(SCHEMA_KEYS[j].key, k.maxKey)) other = &SCHEMA_KEYS[j];
    errs.push_back({std::string(k.section) + "." + k.key,
                    fmt("%s cannot be higher than %s (%ld).", k.label, other ? other->label : k.maxKey, lim)});
    JsonVariantConst fb = fallbackFor(fallback, k.section, k.key);
    sec[k.key] = (fb.as<long>() <= lim) ? fb.as<long>() : lim;   // previous value if it fits, else the limit
  }
  // location: latitude and longitude come as a pair (both empty = use the grid square)
  {
    JsonObject loc = root["location"].as<JsonObject>();
    const bool la = *(loc["lat"] | ""), lo = *(loc["lon"] | "");
    bool already = false;   // a lat or lon that failed its own check already has a (more useful) message
    for (const SettingsError &e : errs) already = already || e.key == "location.lat" || e.key == "location.lon";
    if (la != lo) {
      if (!already)
        errs.push_back({la ? "location.lon" : "location.lat", "Fill in both latitude and longitude, or leave both empty to use your grid square."});
      loc["lat"] = fallbackFor(fallback, "location", "lat");
      loc["lon"] = fallbackFor(fallback, "location", "lon");
      if ((*(loc["lat"] | "")) != (*(loc["lon"] | ""))) {
        loc["lat"] = "";
        loc["lon"] = "";
      }
    }
  }
  normalizeScreens(root, fallback, errs);
}

// ---------------------------------------------------------------- store
SettingsStore::SettingsStore() { resetDefaults(); }

void SettingsStore::resetDefaults() {
  settingsDefaults(doc_);
  rebuild();
}

SettingsStore::LoadResult SettingsStore::load(const char *json, size_t len) {
  LoadResult r;
  JsonDocument in(jsonAllocator());
  if (!json || deserializeJson(in, json, len) || !in.is<JsonObject>()) {
    r.parseError = true;
    r.needsSave = true;
    resetDefaults();
    return r;
  }
  std::string before;
  serializeJson(in, before);
  r.migrated = migrateSettings(in, MIGRATIONS, sizeof MIGRATIONS / sizeof MIGRATIONS[0], SETTINGS_VERSION);
  normalizeSettings(in, defaultsDoc(), r.errors);
  std::string after;
  serializeJson(in, after);
  r.needsSave = r.migrated || before != after;
  doc_.set(in);
  rebuild();
  return r;
}

// Deep merge `src` into `dst` (objects recursively; arrays and scalars replace). `section` names the top-level
// section being merged, for the secret rules.
static void mergeObject(JsonObject dst, JsonObjectConst src, const char *section) {
  for (JsonPairConst kv : src) {
    const char *key = kv.key().c_str();
    JsonVariantConst v = kv.value();
    if (section && isSecret(section, key) && v.is<const char *>() && !strcmp(v.as<const char *>(), "set")) continue;
    if (v.is<JsonObjectConst>() && dst[key].is<JsonObject>()) mergeObject(dst[key].as<JsonObject>(), v.as<JsonObjectConst>(), nullptr);
    else dst[key] = v;
  }
}

// screens[]: posted entries first, in posted order (so error indices match the request), each merged onto the
// current entry with the same id; then the current entries the request did not mention.
static void mergeScreens(JsonObject root, JsonVariantConst src) {
  if (!src.is<JsonArrayConst>()) {
    root["screens"] = src;   // normalisation reports it
    return;
  }
  JsonDocument cur(jsonAllocator());
  cur.set(root["screens"]);
  JsonDocument outDoc(jsonAllocator());
  JsonArray out = outDoc.to<JsonArray>();
  std::vector<std::string> mentioned;
  for (JsonVariantConst item : src.as<JsonArrayConst>()) {
    JsonObject e = out.add<JsonObject>();
    if (item.is<JsonObjectConst>() && item["id"].is<const char *>()) {
      const char *id = item["id"].as<const char *>();
      mentioned.push_back(id);
      for (JsonVariantConst c : cur.as<JsonArrayConst>())
        if (c["id"].is<const char *>() && !strcmp(c["id"].as<const char *>(), id)) {
          e.set(c);
          break;
        }
      mergeObject(e, item.as<JsonObjectConst>(), nullptr);
    } else {
      out[out.size() - 1].set(item);
    }
  }
  for (JsonVariantConst c : cur.as<JsonArrayConst>()) {
    const char *id = c["id"] | "";
    if (std::find(mentioned.begin(), mentioned.end(), id) == mentioned.end()) out.add(c);
  }
  root["screens"] = out;
}

SettingsStore::ApplyResult SettingsStore::apply(const char *json, size_t len, bool atomic) {
  ApplyResult r;
  JsonDocument in(jsonAllocator());
  if (!json || deserializeJson(in, json, len)) {
    r.errors.push_back({"", "That is not valid settings data (JSON)."});
    return r;
  }
  if (!in.is<JsonObject>()) {
    r.errors.push_back({"", "Settings must be a JSON object."});
    return r;
  }
  foldChimeNightMute(in.as<JsonObject>());   // a v1 backup or page
  foldQuietHours(in.as<JsonObject>(), doc_.as<JsonObjectConst>());   // a v1-v3 backup or page
  foldWatchLists(in.as<JsonObject>(), doc_.as<JsonObjectConst>());   // a v1-v4 backup or page
  JsonDocument cand(jsonAllocator());
  cand.set(doc_);
  JsonObject root = cand.as<JsonObject>();
  for (JsonPairConst kv : in.as<JsonObjectConst>()) {
    const char *sec = kv.key().c_str();
    if (!strcmp(sec, "v")) continue;   // the version belongs to the firmware
    if (!strcmp(sec, "screens")) mergeScreens(root, kv.value());
    else if (kv.value().is<JsonObjectConst>() && root[sec].is<JsonObject>())
      mergeObject(root[sec].as<JsonObject>(), kv.value().as<JsonObjectConst>(), sec);
    else root[sec] = kv.value();
  }
  normalizeSettings(cand, doc_, r.errors);
  if (atomic && !r.errors.empty()) return r;
  std::string before, after;
  serializeJson(doc_, before);
  serializeJson(cand, after);
  r.changed = before != after;
  doc_.set(cand);
  rebuild();
  r.ok = r.errors.empty();
  return r;
}

SettingsStore::ApplyResult SettingsStore::post(const char *json, size_t len) { return apply(json, len, true); }
SettingsStore::ApplyResult SettingsStore::restore(const char *json, size_t len) { return apply(json, len, false); }

std::string SettingsStore::toJson(SettingsJson mode) const {
  JsonDocument out(jsonAllocator());
  out.set(doc_);
  if (mode != SettingsJson::File) {
    for (JsonPair sec : out.as<JsonObject>()) {
      if (!sec.value().is<JsonObject>()) continue;
      JsonObject o = sec.value().as<JsonObject>();
      std::vector<std::string> secretKeys;
      for (JsonPair kv : o)
        if (isSecret(sec.key().c_str(), kv.key().c_str())) secretKeys.push_back(kv.key().c_str());
      for (const std::string &k : secretKeys) {
        if (mode == SettingsJson::Backup) o.remove(k);
        else o[k] = (o[k].is<const char *>() && *o[k].as<const char *>()) ? "set" : "";
      }
    }
  }
  std::string s;
  serializeJson(out, s);
  return s;
}

// ---------------------------------------------------------------- typed view
void SettingsStore::rebuild() {
  Settings s;
  JsonObjectConst st = doc_["station"];
  s.call = st["call"] | "W2MXL";
  s.prevCalls.clear();
  for (JsonVariantConst c : st["prevCalls"].as<JsonArrayConst>()) s.prevCalls.push_back(c.as<const char *>());
  s.licensedDate = st["licensedDate"] | "1969-01-01";
  int y, m, d;
  s.licensedYear = parseDate(s.licensedDate.c_str(), y, m, d) ? y : 1969;
  s.name = st["name"] | "";
  s.grid = st["grid"] | "";
  s.tz = st["tz"] | "America/New_York";
  s.tzRule = tzRuleFor(s.tz.c_str());
  s.clock24 = st["clock24"] | false;
  s.bigTime = strcmp(st["bigTime"] | "utc", "local") == 0 ? BigTime::Local : BigTime::Utc;
  s.hostname = st["hostname"] | "w2mxl";
  JsonObjectConst lc = doc_["location"];
  double la, lo;
  if (parseDegrees(lc["lat"] | "", -90, 90, la) && parseDegrees(lc["lon"] | "", -180, 180, lo)) {
    s.haveLocation = true;
    s.lat = la;
    s.lon = lo;
  } else if (gridToLatLon(s.grid.c_str(), la, lo)) {
    s.haveLocation = s.locationFromGrid = true;
    s.lat = la;
    s.lon = lo;
  }
  s.units = strcmp(lc["units"] | "us", "si") == 0 ? Units::Si : Units::Us;
  s.nwsAlerts = lc["nwsAlerts"] | true;
  const char *nl = lc["nwsLevel"] | "all";
  s.nwsLevel = !strcmp(nl, "warnings") ? NwsLevel::Warnings : !strcmp(nl, "watches") ? NwsLevel::Watches : NwsLevel::All;
  s.imagingCloudMax = lc["imagingCloudMax"] | 15;
  JsonObjectConst al = doc_["alerts"];
  s.kThreshold = al["kThreshold"] | 5;
  const char *fc = al["flareClass"] | "M";
  s.flareClass = (fc[0] == 'C' || fc[0] == 'X') ? fc[0] : 'M';
  for (JsonVariantConst e : doc_["screens"].as<JsonArrayConst>()) {
    ScreenCfg c;
    c.id = e["id"] | "";
    c.enabled = e["enabled"] | true;
    c.order = e["order"] | 0;
    c.dwell = e["dwell"] | 8;
    s.screens.push_back(c);
  }
  JsonObjectConst wj = doc_["wsjtx"];
  s.wsjtxEnabled = wj["enabled"] | true;
  s.wsjtxUnicast = strcmp(wj["mode"] | "multicast", "unicast") == 0;
  s.wsjtxAddr = wj["addr"] | "224.0.0.1";
  s.wsjtxPort = wj["port"] | 2237;
  s.highlightCall = wj["highlightCall"] | "";
  for (const char *k : {"watchCalls", "watchDxcc", "watchGrids"}) {
    std::vector<std::string> &dst = !strcmp(k, "watchCalls") ? s.watchCalls : !strcmp(k, "watchDxcc") ? s.watchDxcc : s.watchGrids;
    for (JsonVariantConst c : wj[k].as<JsonArrayConst>()) dst.push_back(c.as<const char *>());
  }
  s.compactDecodes = wj["compactDecodes"] | false;
  JsonObjectConst lb = doc_["logbook"];
  s.logbookSource = lb["source"] | "manual";
  s.startTotal = lb["startTotal"] | 0;
  s.startConfirmed = lb["startConfirmed"] | 0;
  s.milestone = lb["milestone"] | 10000;
  s.showConfirmed = lb["showConfirmed"] | true;
  s.countWsjtx = lb["countWsjtx"] | true;
  s.qrzKey = lb["qrzKey"] | "";
  JsonObjectConst sp = doc_["spots"];
  s.potaEnabled = sp["potaEnabled"] | false;
  s.dxEnabled = sp["dxEnabled"] | false;
  s.spotBands.clear();
  for (JsonVariantConst b : sp["bands"].as<JsonArrayConst>()) s.spotBands.push_back(atoi(b.as<const char *>()));
  s.spotModeCw = s.spotModeSsb = s.spotModeData = false;
  for (JsonVariantConst m : sp["modes"].as<JsonArrayConst>()) {
    const char *ms = m.as<const char *>();
    if (!strcmp(ms, "CW")) s.spotModeCw = true;
    else if (!strcmp(ms, "SSB")) s.spotModeSsb = true;
    else if (!strcmp(ms, "DATA")) s.spotModeData = true;
  }
  for (JsonVariantConst c : sp["potaWatch"].as<JsonArrayConst>()) s.potaWatch.push_back(c.as<const char *>());
  for (JsonVariantConst c : sp["dxWatchDxcc"].as<JsonArrayConst>()) s.dxWatchDxcc.push_back(c.as<const char *>());
  s.maxSpotAgeMin = sp["maxSpotAgeMin"] | 15;
  s.hideRbn = sp["hideRbn"] | false;
  JsonObjectConst nt = doc_["nets"];
  for (JsonVariantConst e : nt["list"].as<JsonArrayConst>()) {
    NetCfg n;
    n.name = e["name"] | "";
    n.day = e["day"] | "daily";
    n.timeMin = parseHHMM(e["time"] | "19:00");
    n.freq = e["freq"] | "";
    n.offset = e["offset"] | "none";
    n.tone = e["tone"] | "";
    s.nets.push_back(n);
  }
  s.netAlertMin = nt["alertMin"] | 5;
  JsonObjectConst ct = doc_["contests"];
  s.contestsBuiltin = ct["builtin"] | true;
  for (JsonVariantConst e : ct["own"].as<JsonArrayConst>()) {
    OwnContest c;
    c.name = e["name"] | "";
    c.start = e["start"] | "";
    c.end = e["end"] | "";
    s.ownContests.push_back(c);
  }
  s.chime = al["chime"] | true;
  s.volume = al["volume"] | 50;
  s.chimeCalling = al["chimeCalling"] | false;
  s.chimeWatch = al["chimeWatch"] | true;
  s.chimeNet = al["chimeNet"] | true;
  s.chimeSevere = al["chimeSevere"] | true;
  s.chimeMilestone = al["chimeMilestone"] | true;
  s.chimeSpace = al["chimeSpace"] | false;
  s.silentStartMin = parseHHMM(al["silentStart"] | "22:00");
  s.silentEndMin = parseHHMM(al["silentEnd"] | "07:00");
  JsonObjectConst dp = doc_["display"];
  s.brightDay = (uint8_t)std::min<int>(dp["brightDay"] | (int)BRIGHTNESS_DAY_DEFAULT, BRIGHTNESS_CAP);
  s.brightNight = (uint8_t)std::min<int>(dp["brightNight"] | (int)BRIGHTNESS_NIGHT_DEFAULT, s.brightDay);
  const char *th = dp["theme"] | "amber";
  s.theme = !strcmp(th, "green") ? Theme::Green : !strcmp(th, "white") ? Theme::White : Theme::Amber;
  s.clockStyle = strcmp(dp["clockStyle"] | "callsign", "big") == 0 ? ClockStyle::Big : ClockStyle::Callsign;
  s.scrollSpeed = dp["scrollSpeed"] | 3;
  for (JsonVariantConst t : dp["customText"].as<JsonArrayConst>()) s.customText.push_back(t.as<const char *>());
  JsonObjectConst sy = doc_["system"];
  s.updateChannel = sy["updateChannel"] | SB_CHANNEL;
  s.pagePassword = sy["pagePassword"] | "";
  s_ = s;
}

SettingsFile settingsFileToLoad(bool mainExists, bool tmpExists) {
  if (mainExists) return SettingsFile::Main;
  return tmpExists ? SettingsFile::Tmp : SettingsFile::None;
}
