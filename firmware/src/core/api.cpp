#include "api.h"

#include <ArduinoJson.h>
#include "json_alloc.h"
#include <string.h>

#include "base64.h"
#include "config.h"
#include "frame.h"
#include "schema_gen.h"

static HttpReply jsonReply(const JsonDocument &doc, int status = 200) {
  HttpReply r;
  r.status = status;
  serializeJson(doc, r.body);
  return r;
}

static HttpReply error(int status, const char *msg) {
  JsonDocument d(jsonAllocator());
  d["ok"] = false;
  d["error"] = msg;
  return jsonReply(d, status);
}

static HttpReply okReply() {
  JsonDocument d(jsonAllocator());
  d["ok"] = true;
  return jsonReply(d);
}

static bool constantTimeEq(const std::string &a, const std::string &b) {
  unsigned diff = a.size() ^ b.size();
  for (size_t i = 0; i < a.size(); i++) diff |= (unsigned char)a[i] ^ (unsigned char)(i < b.size() ? b[i] : 0);
  return diff == 0;
}

bool apiAuthorized(const Settings &s, const std::string &authorization) {
  if (s.pagePassword.empty()) return true;
  static const char kBasic[] = "Basic ";
  if (authorization.compare(0, sizeof kBasic - 1, kBasic) != 0) return false;
  std::string decoded;
  if (!base64Decode(authorization.substr(sizeof kBasic - 1), decoded)) return false;
  return constantTimeEq(decoded, "admin:" + s.pagePassword);
}

static void addErrors(JsonDocument &d, const SettingsErrors &errs) {
  JsonArray a = d["errors"].to<JsonArray>();
  for (const SettingsError &e : errs) {
    JsonObject o = a.add<JsonObject>();
    o["key"] = e.key;
    o["msg"] = e.msg;
  }
}

// POST /api/settings and /api/restore: {ok, errors, settings (masked)}.
static HttpReply applySettings(App &app, Platform &pf, const std::string &body, bool restore) {
  const Settings before = app.settings.get();
  const SettingsStore::ApplyResult r =
      restore ? app.settings.restore(body.data(), body.size()) : app.settings.post(body.data(), body.size());
  bool saved = true;
  if (r.changed) {
    saved = pf.saveSettings(app.settings.toJson(SettingsJson::File));
    app.logbook.onSettingsApplied(before, app.settings.get());
    pf.settingsApplied(before, app.settings.get());
  }
  JsonDocument d(jsonAllocator());
  d["ok"] = r.ok && saved;
  SettingsErrors errs = r.errors;
  if (!saved) errs.push_back({"", "The board could not save the settings to its memory. They apply until a restart."});
  addErrors(d, errs);
  JsonDocument s(jsonAllocator());
  deserializeJson(s, app.settings.toJson(SettingsJson::Masked));
  d["settings"] = s.as<JsonVariantConst>();
  return jsonReply(d);
}

static bool bodyFlag(const std::string &body, const char *key, bool &out) {
  JsonDocument d(jsonAllocator());
  if (deserializeJson(d, body) || !d[key].is<bool>()) return false;
  out = d[key].as<bool>();
  return true;
}

HttpReply apiHandle(App &app, Platform &pf, const std::string &method, const std::string &rawPath,
                    const std::string &body, const std::string &authorization, uint32_t nowMs) {
  std::string path = rawPath.substr(0, rawPath.find('?'));
  if (path.size() > 1 && path.back() == '/') path.pop_back();
  const bool get = method == "GET", post = method == "POST";

  if (post && !apiAuthorized(app.settings.get(), authorization)) {
    HttpReply r = error(401, "This board has a page password. User name: admin.");
    r.headers.push_back({"WWW-Authenticate", "Basic realm=\"W2MXL\""});
    return r;
  }

  if (get && path == "/api/settings") {
    HttpReply r;
    r.body = app.settings.toJson(SettingsJson::Masked);
    return r;
  }
  if (post && path == "/api/settings") return applySettings(app, pf, body, false);
  if (post && path == "/api/restore") return applySettings(app, pf, body, true);
  if (get && path == "/api/schema") {
    HttpReply r;
    r.body = SCHEMA_JSON;
    return r;
  }
  if (get && path == "/api/screens") {
    const PlatformStatus st = pf.status();
    ScreenCtx ctx{app.settings.get(), st.clock, app.data, 0, false};
    ctx.nowMs = nowMs;
    JsonDocument d(jsonAllocator());
    JsonArray a = d.to<JsonArray>();
    size_t n;
    const ScreenDef *const *all = allScreens(n);
    for (size_t i = 0; i < n; i++) {
      JsonObject o = a.add<JsonObject>();
      o["id"] = all[i]->id;
      o["title"] = all[i]->title;
      o["tier"] = (int)all[i]->tier;
      o["defaultDwell"] = all[i]->defaultDwellS;
      o["optionsSchema"] = all[i]->optionsSchema;
      o["available"] = all[i]->available(ctx);
      o["group"] = screenGroup(all[i]->id);
      o["groupTitle"] = screenGroupTitle(screenGroup(all[i]->id));
      o["interrupts"] = all[i]->alertNow != nullptr;   // ambient, but comes up at once for something new
    }
    return jsonReply(d);
  }
  if (get && path == "/api/status") {
    const PlatformStatus st = pf.status();
    JsonDocument d(jsonAllocator());
    d["fw"] = FW_VERSION;
    d["channel"] = app.settings.get().updateChannel;
    d["uptimeS"] = st.uptimeS;
    JsonObject w = d["wifi"].to<JsonObject>();
    w["ssid"] = st.ssid;
    w["rssi"] = st.rssi;
    w["ip"] = st.ip;
    JsonObject t = d["time"].to<JsonObject>();
    t["source"] = timeSourceName(st.clock.source);
    t["epoch"] = st.clock.epoch;
    d["screen"] = app.screenId();
    d["demo"] = app.demo();
    d["testPattern"] = app.testPattern();
    d["safeMode"] = st.safeMode;
    JsonDocument feeds(jsonAllocator());
    if (deserializeJson(feeds, feedsStatusJson(app.settings.get(), app.data, st.clock.valid() ? st.clock.epoch : 0)) ||
        !feeds.is<JsonObject>())
      feeds.to<JsonObject>();
    d["feeds"] = feeds.as<JsonVariantConst>();
    JsonDocument wj(jsonAllocator());
    if (deserializeJson(wj, wsjtxStatusJson(app.settings.get(), app.data.wsjtx, nowMs, st.wsjtxListen)) ||
        !wj.is<JsonObject>())
      wj.to<JsonObject>();
    d["wsjtx"] = wj.as<JsonVariantConst>();
    {
      const LogbookInfo li = app.logbook.info(app.settings.get());
      JsonObject lb = d["logbook"].to<JsonObject>();
      lb["total"] = li.total;
      if (li.hasConfirmed) lb["confirmed"] = li.confirmed;
      else lb["confirmed"] = nullptr;
      lb["next"] = li.next;
      lb["nextLabel"] = Logbook::label(li.next);
      lb["toGo"] = li.toGo;
      lb["frac"] = li.frac;
      lb["wsjtxAdded"] = li.wsjtxAdded;
    }
    JsonObject au = d["audio"].to<JsonObject>();
    au["ok"] = st.audioOk;
    au["lastError"] = st.audioError;
    d["heapFree"] = st.heapFree;
    JsonObject hp = d["heap"].to<JsonObject>();
    hp["internalFree"] = st.heap.internalFree;
    hp["internalLargest"] = st.heap.internalLargest;
    hp["internalMinFree"] = st.heap.internalMin;
    hp["psramFree"] = st.heap.psramFree;
    hp["psramLargest"] = st.heap.psramLargest;
    hp["tlsInPsram"] = st.heap.tlsInPsram;
    d["selfHealRestarts"] = st.selfHealRestarts;
    {
      const PanelStatus &ps = st.panel;
      JsonObject pn = d["panel"].to<JsonObject>();
      pn["ok"] = ps.ok;
      pn["restarts"] = ps.restarts;
      pn["timerRestarts"] = ps.timerRestarts;
      pn["healthRestarts"] = ps.healthRestarts;
      pn["manualRestarts"] = ps.manualRestarts;
      pn["inPlace"] = ps.inPlace;
      pn["failed"] = ps.failed;
      pn["lastResult"] = ps.lastResult;
      pn["lastDarkUs"] = ps.lastDarkUs;
      pn["maxDarkUs"] = ps.maxDarkUs;
      if (ps.lastRestartAgoS >= 0) pn["lastRestartAgoS"] = ps.lastRestartAgoS;
      else pn["lastRestartAgoS"] = nullptr;
      pn["bootTest"] = ps.bootTest;
      pn["healthOk"] = ps.healthOk;
      pn["health"] = ps.health;
      pn["healthChecks"] = ps.healthChecks;
      pn["healthFails"] = ps.healthFails;
      pn["lastFail"] = ps.lastFail;
      if (ps.lastFailAgoS >= 0) pn["lastFailAgoS"] = ps.lastFailAgoS;
      else pn["lastFailAgoS"] = nullptr;
    }
    return jsonReply(d);
  }
  if (get && path == "/api/frame") {
    HttpReply r;
    r.contentType = "application/octet-stream";
    r.body.resize(FRAME_RGB565_BYTES);
    frameToRgb565(app.frame, (uint8_t *)&r.body[0]);
    r.headers.push_back({"Cache-Control", "no-store"});
    return r;
  }
  static const char kShow[] = "/api/screen/";
  if (post && path.compare(0, sizeof kShow - 1, kShow) == 0 && path.size() > sizeof kShow + 4 &&
      path.compare(path.size() - 5, 5, "/show") == 0) {
    const std::string id = path.substr(sizeof kShow - 1, path.size() - (sizeof kShow - 1) - 5);
    if (!app.showNow(id.c_str(), nowMs)) return error(404, "There is no screen with that name.");
    return okReply();
  }
  if (post && (path == "/api/demo" || path == "/api/test-pattern")) {
    bool on;
    if (!bodyFlag(body, "on", on)) return error(400, "Send {\"on\": true} or {\"on\": false}.");
    if (path == "/api/demo") app.setDemo(on, nowMs);
    else app.setTestPattern(on);
    JsonDocument d(jsonAllocator());
    d["ok"] = true;
    d["on"] = on;
    return jsonReply(d);
  }
  if (get && path == "/api/backup") {
    HttpReply r;
    r.body = app.settings.toJson(SettingsJson::Backup);
    // The QSO total as the logbook screen shows it (startTotal + the contacts WSJT-X added since) goes in as
    // startTotal, so a restore brings back the whole count: a changed startTotal starts the added count again from 0
    // (Logbook::onSettingsApplied), on this board or a new one.
    JsonDocument d(jsonAllocator());
    if (!deserializeJson(d, r.body) && d["logbook"].is<JsonObject>()) {
      uint32_t total = app.logbook.total(app.settings.get());
      if (total > 999999) total = 999999;   // schema logbook.startTotal max
      d["logbook"]["startTotal"] = total;
      r.body.clear();
      serializeJson(d, r.body);
    }
    r.headers.push_back({"Content-Disposition", "attachment; filename=shack-board-settings.json"});
    return r;
  }
  if (post && path == "/api/update/check") {
    pf.requestUpdateCheck();
    JsonDocument d(jsonAllocator());
    d["started"] = true;
    return jsonReply(d);
  }
  if (post && path == "/api/chime-test") {
    int vol = app.settings.get().volume;   // no body / {} = the saved volume; {"volume":N} tries N without saving it
    if (!body.empty()) {
      JsonDocument d(jsonAllocator());
      if (deserializeJson(d, body)) return error(400, "Send {\"volume\": 0 to 100}, or nothing to use the saved volume.");
      if (!d["volume"].isNull()) {
        if (!d["volume"].is<int>() || d["volume"].is<bool>() || d["volume"].as<int>() < 0 || d["volume"].as<int>() > 100)
          return error(400, "Volume must be a whole number from 0 to 100.");
        vol = d["volume"].as<int>();
      }
    }
    if (!pf.chimeTest(vol)) return error(503, "The speaker is not working on this board.");
    return okReply();
  }
  if (post && path == "/api/reboot") {
    pf.requestReboot();
    return okReply();
  }
  if (post && path == "/api/factory-reset") {
    JsonDocument d(jsonAllocator());
    if (deserializeJson(d, body) || !d["confirm"].is<const char *>() || strcmp(d["confirm"].as<const char *>(), "RESET"))
      return error(400, "To erase everything, send {\"confirm\": \"RESET\"}.");
    pf.requestFactoryReset();
    return okReply();
  }
  if (path.compare(0, 5, "/api/") == 0 || path == "/api") {
    if (!get && !post) return error(405, "Only GET and POST are used here.");
    return error(404, "Not found.");
  }
  return error(404, "Not found.");
}
