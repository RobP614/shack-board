// W2MXL Shack Board simulator for the Mac. It runs the firmware's portable core (src/core: settings, screens,
// rotation, demo, the HTTP API) against the real clock and serves the setup page from firmware/data/ plus the same
// /api/* the board answers (core/api.cpp), on http://localhost:8064. The web app's live preview polls /api/frame,
// so what it shows is exactly what the panel would show.
//
//   ./sb-sim                          serve (settings kept in firmware/sim/settings.json)
//   ./sb-sim --ansi                   also draw the panel in the terminal (24-bit color)
//   ./sb-sim --port 8080 --data DIR --settings FILE
//   ./sb-sim --dump-frames OUT.json   write the web mock's preview frames (+ the screen list) and exit
//
// Feeds (ARCHITECTURE section 8), polled by the same core FeedRunner the board uses:
//   default                           offline: relay/test/fixtures/board (<feed>.json, else the first <feed>_*.json),
//                                     timestamps moved to "now"; wx files are US units, converted for "si"
//   --fixtures DIR                    offline from another folder (e.g. firmware/sim/fixtures)
//   --relay URL                       live relay over libcurl, e.g. http://localhost:8787 (cd relay && npx wrangler dev)
//
// WSJT-X (ARCHITECTURE section 9): like the board, the sim listens for WSJT-X's UDP messages per the wsjtx settings
// (multicast 224.0.0.1:2237 by default, or plain unicast on the port) and feeds them to the same core parser. Test it
// without a radio: python3 firmware/tools/wsjtx_fake.py --speed 5.   --no-wsjtx turns the listener off.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <curl/curl.h>
#include <dirent.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "httplib.h"

#include "config.h"
#include "core/api.h"
#include "core/app.h"
#include "core/base64.h"
#include "core/demo.h"
#include "core/frame.h"
#include "core/screens/registry.h"
#include "core/screens/system.h"
#include "core/screens/views.h"

static App app;
static std::mutex appMu;   // the render thread and the HTTP worker threads share `app`
static std::string settingsPath;
// logbook.json lives next to the settings file (the board keeps both on LittleFS).
static std::string logbookPath() {
  const size_t slash = settingsPath.rfind('/');
  return (slash == std::string::npos ? std::string() : settingsPath.substr(0, slash + 1)) + "logbook.json";
}
static std::atomic<bool> quitting{false};
static std::atomic<uint32_t> pendingRestartMs{0};
static std::atomic<bool> pendingFactoryReset{false};
static const auto t0 = std::chrono::steady_clock::now();
static std::mutex wsjtxMu;
static std::string wsjtxListenDesc;   // "" = not listening

static uint32_t millisNow() {
  return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}

static Clock wallClock() {
  Clock c;
  c.epoch = (int64_t)time(nullptr);
  c.source = TimeSource::Ntp;
  return c;
}

static std::string exeDir(const char *argv0) {
  char buf[4096] = "";
#if defined(__APPLE__)
  uint32_t n = sizeof buf;
  if (_NSGetExecutablePath(buf, &n) != 0) snprintf(buf, sizeof buf, "%s", argv0);
#else
  const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n > 0) buf[n] = 0;
  else snprintf(buf, sizeof buf, "%s", argv0);
#endif
  char real[4096];
  const char *p = realpath(buf, real) ? real : buf;
  std::string s(p);
  const size_t slash = s.rfind('/');
  return slash == std::string::npos ? std::string(".") : s.substr(0, slash);
}

static bool readFile(const std::string &path, std::string &out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

// Same as the board: write settings.tmp, then rename over settings.json.
static bool writeFileAtomic(const std::string &path, const std::string &data) {
  const std::string tmp = path + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    if (!f) return false;
  }
  return rename(tmp.c_str(), path.c_str()) == 0;
}

// ---------------------------------------------------------------- platform
class SimPlatform : public Platform {
 public:
  PlatformStatus status() override {
    PlatformStatus st;
    st.wifiUp = true;
    st.ssid = "simulator";
    st.ip = "127.0.0.1";
    st.rssi = -50;
    st.uptimeS = millisNow() / 1000;
    st.heapFree = 0;
    st.safeMode = false;
    st.clock = wallClock();
    {
      std::lock_guard<std::mutex> lock(wsjtxMu);
      st.wsjtxListen = wsjtxListenDesc;
    }
    st.audioOk = true;   // pretend, so the setup page's Test chime button can be tried
    return st;
  }
  bool saveSettings(const std::string &json) override {
    const bool ok = writeFileAtomic(settingsPath, json);
    printf("sim: settings %s %s\n", ok ? "saved to" : "FAILED to save to", settingsPath.c_str());
    return ok;
  }
  void requestReboot() override {
    printf("sim: reboot requested (restarting the screens in 1.5 s)\n");
    pendingRestartMs = millisNow() + 1500;
  }
  void requestFactoryReset() override {
    printf("sim: factory reset requested (settings erased in 1.5 s)\n");
    pendingFactoryReset = true;
    pendingRestartMs = millisNow() + 1500;
  }
  void requestUpdateCheck() override { printf("sim: update check requested (the board would fetch its manifest)\n"); }
  bool chimeTest(int volume) override {
    printf("sim: test chime requested at volume %d (the board would play it; the simulator has no speaker)\n", volume);
    return true;
  }
  void settingsApplied(const Settings &, const Settings &after) override {
    printf("sim: settings applied (call %s, tz %s)\n", after.call.c_str(), after.tz.c_str());
  }
};
static SimPlatform platform;

static bool fileExists(const std::string &p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0;
}

// Same choice as the board (core settingsFileToLoad): settings.json, else a leftover settings.json.tmp.
static void loadSettings() {
  const std::string tmp = settingsPath + ".tmp";
  const SettingsFile which = settingsFileToLoad(fileExists(settingsPath), fileExists(tmp));
  const std::string path = which == SettingsFile::Tmp ? tmp : settingsPath;
  std::string json;
  if (which == SettingsFile::None || !readFile(path, json)) {
    printf("sim: no %s yet, using defaults\n", settingsPath.c_str());
    return;
  }
  if (which == SettingsFile::Tmp) printf("sim: %s missing, loading %s\n", settingsPath.c_str(), tmp.c_str());
  const SettingsStore::LoadResult r = app.settings.load(json.data(), json.size());
  if (r.parseError) {
    const std::string bad = settingsPath.substr(0, settingsPath.size() - 5) + ".bad.json";
    rename(path.c_str(), bad.c_str());
    printf("sim: %s is not valid JSON; kept as %s, using defaults\n", path.c_str(), bad.c_str());
    return;
  }
  for (const SettingsError &e : r.errors) printf("sim: settings %s: %s (default used)\n", e.key.c_str(), e.msg.c_str());
  if (r.needsSave || which == SettingsFile::Tmp) writeFileAtomic(settingsPath, app.settings.toJson(SettingsJson::File));
}

// ---------------------------------------------------------------- feeds
static std::string fixturesDir;   // offline source (used when relayBase is empty)
static std::string relayBase;     // live source

// <feed>.json, else the alphabetically first <feed>_*.json. "" = none.
static std::string fixtureFile(const char *feed) {
  const std::string exact = fixturesDir + "/" + feed + ".json";
  if (fileExists(exact)) return exact;
  std::vector<std::string> names;
  if (DIR *d = opendir(fixturesDir.c_str())) {
    const std::string prefix = std::string(feed) + "_";
    while (dirent *e = readdir(d)) {
      const std::string n = e->d_name;
      if (n.compare(0, prefix.size(), prefix) == 0 && n.size() > 5 && n.compare(n.size() - 5, 5, ".json") == 0)
        names.push_back(n);
    }
    closedir(d);
  }
  if (names.empty()) return "";
  std::sort(names.begin(), names.end());
  return fixturesDir + "/" + names[0];
}

static void toCelsius(JsonVariant v) {
  if (v.is<float>()) v.set(std::round((v.as<float>() - 32.0f) * 5.0f / 9.0f * 10.0f) / 10.0f);
}
static void toKmh(JsonVariant v) {
  if (v.is<float>()) v.set(std::round(v.as<float>() * 1.609344f * 10.0f) / 10.0f);
}

// A fixture as if the relay had just built it: ts = now and every other time moved by the same amount, so alerts
// stay "in effect" and the data is fresh. Bodies that are not a v:1 object (an error body) are served as they are.
static int fixtureGet(const FeedRequest &req, std::string &body) {
  const std::string path = fixtureFile(feedName(req.id));
  if (path.empty() || !readFile(path, body)) return 404;
  JsonDocument doc;
  if (deserializeJson(doc, body) || !doc["ts"].is<int64_t>()) return 200;
  const int64_t now = (int64_t)time(nullptr), shift = now - doc["ts"].as<int64_t>();
  doc["ts"] = now;
  if (doc["updated"].is<int64_t>() && doc["updated"].as<int64_t>() > 0) doc["updated"] = doc["updated"].as<int64_t>() + shift;
  for (JsonObject a : doc["alerts"].as<JsonArray>()) {
    for (const char *k : {"onset", "ends"})
      if (a[k].is<int64_t>() && a[k].as<int64_t>() > 0) a[k] = a[k].as<int64_t>() + shift;
  }
  for (JsonObject s : doc["spots"].as<JsonArray>())   // pota / dx: spot ages stay as recorded
    if (s["time"].is<int64_t>()) s["time"] = s["time"].as<int64_t>() + shift;
  if (req.id == FEED_WX && req.siUnits) {   // fixture files are US units, like the relay's default
    for (const char *k : {"t", "feels"}) toCelsius(doc["cur"][k]);
    for (const char *k : {"wind", "gust"}) toKmh(doc["cur"][k]);
    for (JsonObject d : doc["daily"].as<JsonArray>()) {
      toCelsius(d["hi"]);
      toCelsius(d["lo"]);
    }
  }
  body.clear();
  serializeJson(doc, body);
  return 200;
}

static size_t curlWrite(char *p, size_t size, size_t n, void *ud) {
  std::string *s = (std::string *)ud;
  if (s->size() + size * n > FEED_MAX_BODY) return 0;   // same body limit as the board
  s->append(p, size * n);
  return size * n;
}

// One GET of relayBase + path. HTTP status, or a negative curl error (the board's transport errors are negative too).
static int relayGet(const FeedRequest &req, std::string &body) {
  CURL *c = curl_easy_init();
  if (!c) return -1;
  const std::string url = relayBase + req.path;
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, curlWrite);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &body);
  curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, (long)FEED_HTTP_TIMEOUT_MS);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, (long)FEED_HTTP_TIMEOUT_MS);
  curl_easy_setopt(c, CURLOPT_USERAGENT, "ShackBoard-sim/" FW_VERSION);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  const CURLcode rc = curl_easy_perform(c);
  long code = 0;
  if (rc == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
  curl_easy_cleanup(c);
  return rc == CURLE_OK ? (int)code : -(int)rc;
}

// The board's fetch task (hal/fetch.cpp), minus TLS: one feed at a time, scheduling and parsing in core FeedRunner.
static void feedLoop() {
  while (!quitting) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    FeedRequest req;
    bool due;
    {
      std::lock_guard<std::mutex> lock(appMu);
      due = app.feeds.due(app.settings.get(), app.data, millisNow(), req);
    }
    if (!due) continue;
    std::string body;
    const int status = relayBase.empty() ? fixtureGet(req, body) : relayGet(req, body);
    bool good;
    {
      std::lock_guard<std::mutex> lock(appMu);
      good = app.feeds.complete(app.data, req, status, body.data(), body.size(), millisNow(), (int64_t)time(nullptr));
    }
    if (!good) printf("sim: feed %s failed (%d)\n", req.path, status);
  }
}

// ---------------------------------------------------------------- WSJT-X listener
// The board's hal/wsjtx_udp.cpp on POSIX sockets: (re)bind when the wsjtx settings change, drop datagrams over
// WSJTX_MAX_PACKET, parse each one under the app lock. SO_REUSEADDR/SO_REUSEPORT so it shares the port with
// GridTracker / JTAlert / wsjtx_capture.py on the same Mac (multicast only: unicast delivery goes to one socket).
struct WsjtxListenCfg {
  bool on = false, unicast = false;
  std::string addr;
  int port = 0;
  bool operator==(const WsjtxListenCfg &o) const {
    return on == o.on && unicast == o.unicast && addr == o.addr && port == o.port;
  }
};

static int wsjtxOpen(const WsjtxListenCfg &c, std::string &desc) {
  const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  if (fd < 0) return -1;
  const int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#ifdef SO_REUSEPORT
  setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)c.port);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, (sockaddr *)&a, sizeof a) != 0) {
    printf("sim: WSJT-X: cannot bind UDP port %d (%s)\n", c.port, strerror(errno));
    close(fd);
    return -1;
  }
  char buf[64];
  if (c.unicast) {
    snprintf(buf, sizeof buf, "unicast 127.0.0.1:%d", c.port);
  } else {
    ip_mreq m{};
    m.imr_multiaddr.s_addr = inet_addr(c.addr.c_str());
    m.imr_interface.s_addr = htonl(INADDR_ANY);
    if (setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) != 0) {
      printf("sim: WSJT-X: cannot join %s (%s)\n", c.addr.c_str(), strerror(errno));
      close(fd);
      return -1;
    }
    snprintf(buf, sizeof buf, "%s:%d", c.addr.c_str(), c.port);
  }
  desc = buf;
  printf("sim: WSJT-X: listening on %s\n", buf);
  return fd;
}

static void wsjtxLoop() {
  int fd = -1;
  WsjtxListenCfg cur;
  uint32_t retryAt = 0;
  uint8_t buf[2048];
  while (!quitting) {
    WsjtxListenCfg want;
    {
      std::lock_guard<std::mutex> lock(appMu);
      const Settings &s = app.settings.get();
      want.on = s.wsjtxEnabled;
      want.unicast = s.wsjtxUnicast;
      want.addr = s.wsjtxAddr;
      want.port = s.wsjtxPort;
    }
    const uint32_t now = millisNow();
    if (fd >= 0 && !(want == cur)) {
      close(fd);
      fd = -1;
      std::lock_guard<std::mutex> lock(wsjtxMu);
      wsjtxListenDesc.clear();
      printf("sim: WSJT-X: settings changed, listener restarted\n");
    }
    if (fd < 0 && want.on && (int32_t)(now - retryAt) >= 0) {
      std::string desc;
      fd = wsjtxOpen(want, desc);
      cur = want;
      retryAt = now + 10000;
      std::lock_guard<std::mutex> lock(wsjtxMu);
      wsjtxListenDesc = fd >= 0 ? desc : "";
    }
    if (fd < 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
      continue;
    }
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 250) <= 0) continue;
    const ssize_t n = recv(fd, buf, sizeof buf, 0);
    if (n <= 0 || n > (ssize_t)WSJTX_MAX_PACKET) continue;   // the board's queue slots are WSJTX_MAX_PACKET bytes
    std::lock_guard<std::mutex> lock(appMu);
    app.wsjtxPacket(buf, (size_t)n, millisNow());
  }
  if (fd >= 0) close(fd);
}

// ---------------------------------------------------------------- terminal preview
static void drawAnsi(const Frame &f) {
  std::string out = "\x1b[H";   // home; two pixel rows per text line with the upper-half block
  for (int y = 0; y < FRAME_H; y += 2) {
    for (int x = 0; x < FRAME_W; x++) {
      const uint32_t a = f.get(x, y), b = f.get(x, y + 1);
      char cell[64];
      snprintf(cell, sizeof cell, "\x1b[38;2;%u;%u;%um\x1b[48;2;%u;%u;%um\xE2\x96\x80", (a >> 16) & 255, (a >> 8) & 255,
               a & 255, (b >> 16) & 255, (b >> 8) & 255, b & 255);
      out += cell;
    }
    out += "\x1b[0m\n";
  }
  fwrite(out.data(), 1, out.size(), stdout);
  fflush(stdout);
}

static void renderLoop(bool ansi) {
  Frame last;
  bool haveLast = false;
  if (ansi) printf("\x1b[2J");
  while (!quitting) {
    const uint32_t now = millisNow();
    {
      std::lock_guard<std::mutex> lock(appMu);
      const uint32_t at = pendingRestartMs;
      if (at && (int32_t)(now - at) >= 0) {
        pendingRestartMs = 0;
        if (pendingFactoryReset.exchange(false)) {
          remove(settingsPath.c_str());
          remove(logbookPath().c_str());
          app.settings.resetDefaults();
          app.logbook.reset();
          printf("sim: factory reset done (the board would also forget WiFi and open its setup portal)\n");
        }
        app.setDemo(false, now);
        app.setTestPattern(false);
        app.begin(now, true);
      }
      app.tick(now, wallClock());
      if (app.logbook.dirty()) {
        app.logbook.clearDirty();
        writeFileAtomic(logbookPath(), app.logbook.toJson());
        printf("sim: logbook saved (WSJT-X added %u)\n", (unsigned)app.logbook.wsjtxAdded());
      }
      if (ansi && (!haveLast || memcmp(last.rgb, app.frame.rgb, sizeof last.rgb) != 0)) {
        last = app.frame;
        haveLast = true;
        drawAnsi(last);
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}

// ---------------------------------------------------------------- --dump-frames
// The web mock's preview frames. Kinds:
//   page frames : every page of every registered screen with the demo fixture data ("page": 0-based). The mock cycles
//                 them within the screen's dwell like the rotation; the page-1 frame is also "main": true.
//                 "ms" (boot only) = how long that frame shows (the greeting is a timed sequence, not pages).
//   pulse frames: the dim half of an alert pulse for a page ("pulse": true), shown 400 ms of each second for 10 s.
//   rx frames   : ON AIR while receiving between his transmissions ("rx": true, "page"): the mock shows them in its
//                 fake QSO's receive slots.
//   variants    : other settings or data, no "page" (for the frame gallery and review).
typedef void (*DataTweak)(DataStore &);
enum DumpKind { PAGE, PULSE, RX, VARIANT };
struct DumpCase {
  const char *name;
  const char *screen;
  const char *settingsJson;   // POSTed onto the defaults (nullptr = defaults)
  int64_t epoch;
  TimeSource source;
  uint32_t msInScreen;
  int page;
  DumpKind kind;
  DataTweak tweak;            // changes to the demo data (nullptr = none)
  uint32_t showMs;            // boot sequence only
};

static void wsjtxBand(DataStore &d, uint64_t hz, const char *mode, const char *band) {
  WsjtxClient &c = d.wsjtx.clients[0];
  c.st.dialHz = hz;
  snprintf(c.st.mode, sizeof c.st.mode, "%s", mode);
  snprintf(c.band, sizeof c.band, "%s", band);
}

// Replaces the demo decode rows (the decodes screen re-reads calls from the parsed message).
static void wsjtxRows(DataStore &d, std::initializer_list<std::pair<const char *, int>> rows,
                      std::initializer_list<DecodeClass> kinds) {
  WsjtxState &w = d.wsjtx;
  w.clearDecodes();
  auto k = kinds.begin();
  for (const auto &x : rows) {
    WsjtxDecodeRow r;
    r.snr = (int16_t)x.second;
    snprintf(r.band, sizeof r.band, "20M");
    snprintf(r.mode, sizeof r.mode, "~");
    snprintf(r.text, sizeof r.text, "%s", x.first);
    parseFtMessage(r.text, r.msg);
    r.cls = *k++;
    w.addDecodeRow(r);
  }
}

static void wxCode(DataStore &d, int code, bool day) {
  d.wx.cur.code = code;
  d.wx.cur.day = day;
}

static void spotTweak(Spot &s, uint32_t khz10, const char *mode) {
  s.freqKhz10 = khz10;
  snprintf(s.mode, sizeof s.mode, "%s", mode);
}
static void dxLong(DataStore &d) {
  Spot &s = d.dx.s[0];
  snprintf(s.call, sizeof s.call, "VP2V/W2MXL");
  countryShort("Tristan da Cunha & Gough Islands", s.country, sizeof s.country);
  snprintf(s.tag, sizeof s.tag, "10M");
  spotTweak(s, 280740, "FT8");
  s.time = DEMO_EPOCH - 59 * 60;
}
static void logbookTweak(DataStore &d, uint32_t total, uint32_t cfm, uint32_t next) {
  LogbookInfo &l = d.ev.logbook;
  l.total = total;
  l.hasConfirmed = cfm > 0;
  l.confirmed = cfm;
  l.next = next;
  l.toGo = next - total;
}
// Demo time: Monday 2026-12-07 16:34 EST (21:34Z).
static const char NET_LONG[] = "{\"nets\":{\"list\":[{\"name\":\"W2MXL SUNDAY NET\",\"day\":\"mon\",\"time\":\"17:19\","
                               "\"freq\":\"147.255\",\"offset\":\"+\",\"tone\":\"123.0\"}]}}";
static const char NET_SIMPLEX[] = "{\"station\":{\"clock24\":true},\"nets\":{\"list\":[{\"name\":\"ARES NET\",\"day\":"
                                  "\"tue\",\"time\":\"20:00\",\"freq\":\"3.920\"}]}}";
static const char CONTEST_LIVE[] = "{\"contests\":{\"builtin\":false,\"own\":[{\"name\":\"ARRL DX SSB\",\"start\":"
                                   "\"2026-12-07T12:00Z\",\"end\":\"2026-12-08T03:34Z\"}]}}";
static const char CONTEST_LONG[] = "{\"contests\":{\"builtin\":false,\"own\":[{\"name\":\"WINTER FIELD DAY\",\"start\":"
                                   "\"2026-12-09T03:34Z\",\"end\":\"2026-12-10T03:34Z\"}]}}";

static int dumpFrames(const std::string &out) {
  static const int64_t SUMMER = 1782938040;   // 2026-07-01 20:34 UTC = 4:34P EDT
  static const int64_t T = DEMO_EPOCH;
  static const int64_t DAY = DEMO_EPOCH - 6 * 3600;   // 10:34 EST: bands with the day ratings
  static const TimeSource N = TimeSource::Ntp;
  static const DumpCase cases[] = {
      {"clock", "clock", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"clock_p2", "clock", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"clock_big", "clock", "{\"display\":{\"clockStyle\":\"big\"}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"clock_24h", "clock", "{\"station\":{\"clock24\":true}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"clock_local", "clock", "{\"station\":{\"bigTime\":\"local\"}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"clock_big_local", "clock", "{\"display\":{\"clockStyle\":\"big\"},\"station\":{\"bigTime\":\"local\"}}", T, N,
       0, 0, VARIANT, nullptr, 0},
      {"clock_green", "clock", "{\"display\":{\"theme\":\"green\"}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"clock_white", "clock", "{\"display\":{\"theme\":\"white\"}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"clock_summer", "clock", nullptr, SUMMER, N, 0, 0, VARIANT, nullptr, 0},
      {"clock_notime", "clock", nullptr, T, TimeSource::None, 0, 0, VARIANT, nullptr, 0},
      {"boot_0", "boot", nullptr, T, N, 0, 0, PAGE, nullptr, BOOT_STAGE_MS},
      {"boot_1", "boot", nullptr, T, N, 900, 1, PAGE, nullptr, BOOT_STAGE_MS},
      {"boot_2", "boot", nullptr, T, N, 1800, 2, PAGE, nullptr, BOOT_STAGE_MS},
      {"boot_end", "boot", nullptr, T, N, 2700, 3, PAGE, nullptr, BOOT_END_MS},
      {"test", "test", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"test_p2", "test", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"test_p3", "test", nullptr, T, N, 0, 2, PAGE, nullptr, 0},
      {"test_p4", "test", nullptr, T, N, 0, 3, PAGE, nullptr, 0},
      {"weather_now", "weather_now", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"weather_now_p2", "weather_now", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"wx_clear", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 0, true); }, 0},
      {"wx_clear_night", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 0, false); }, 0},
      {"wx_partly", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 2, true); }, 0},
      {"wx_partly_night", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 2, false); }, 0},
      {"wx_cloudy", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 3, true); }, 0},
      {"wx_fog", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 45, true); }, 0},
      {"wx_drizzle", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 53, true); }, 0},
      {"wx_snow", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 73, true); }, 0},
      {"wx_thunder", "weather_now", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wxCode(d, 95, true); }, 0},
      {"weather_si", "weather_now", "{\"location\":{\"units\":\"si\"},\"station\":{\"clock24\":true}}", T, N, 0, 0,
       VARIANT,
       [](DataStore &d) {
         d.wx.siUnits = true;
         d.wx.cur.t = -12;
         d.wx.cur.wind = 19;
       },
       0},
      {"weather_hot", "weather_now", nullptr, T, N, 0, 1, VARIANT,
       [](DataStore &d) {
         wxCode(d, 0, true);
         d.wx.cur.t = 104;
         d.wx.cur.rh = 100;
       },
       0},
      {"forecast", "forecast", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"forecast_p2", "forecast", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"forecast_kinds", "forecast", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         d.wx.daily[0].code = 71;
         d.wx.daily[1].code = 95;
         d.wx.daily[2].code = 45;
         d.wx.daily[1].hi = -12;
       },
       0},
      {"sun_moon", "sun_moon", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"sun_moon_p2", "sun_moon", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"sun_moon_24h", "sun_moon", "{\"station\":{\"clock24\":true}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"night_sky", "night_sky", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"night_sky_p2", "night_sky", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"night_nogo", "night_sky", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         for (int i = 0; i < NIGHT_HOURS; i++) d.wx.cloud[i] = 85;
         d.wx.cloudAvg = 85;
       },
       0},
      {"night_unknown", "night_sky", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         for (int i = 0; i < NIGHT_HOURS; i++) d.wx.cloud[i] = -1;
         d.wx.cloudAvg = -1;
       },
       0},
      {"bands", "bands", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"bands_p2", "bands", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"bands_day", "bands", nullptr, DAY, N, 0, 0, VARIANT, nullptr, 0},
      {"bands_day_p2", "bands", nullptr, DAY, N, 0, 1, VARIANT, nullptr, 0},
      {"bands_unknown", "bands", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         d.bands.sfi = d.bands.k = d.bands.a = -1;
         memset(d.bands.day, 0, sizeof d.bands.day);
         memset(d.bands.night, 0, sizeof d.bands.night);
       },
       0},
      {"severe", "severe", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"severe_p2", "severe", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"severe_dim", "severe", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"severe_p2dim", "severe", nullptr, T, N, 700, 1, PULSE, nullptr, 0},
      {"severe_amber", "severe", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         snprintf(d.alerts.a[0].event, sizeof d.alerts.a[0].event, "WIND CHILL ADVISORY");
         d.alerts.a[0].sev = 2;
         d.alerts.a[0].ends = 0;
       },
       0},
      {"severe_tstorm", "severe", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) { snprintf(d.alerts.a[0].event, sizeof d.alerts.a[0].event, "SEVERE THUNDERSTORM WARNING"); }, 0},
      {"space", "space", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"space_p2", "space", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"space_dim", "space", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"space_red", "space", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         d.space.kp = 8.3f;
         d.space.g = 4;
         snprintf(d.space.xray, sizeof d.space.xray, "X1.0");
         d.space.r = 3;
       },
       0},
      // WSJT-X (demo: transmitting on 14.074 FT8, K9ABC calling, K9ABC logged)
      {"onair", "onair", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"onair_p2", "onair", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"onair_dim", "onair", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"onair_rx", "onair", nullptr, T, N, 0, 0, RX, [](DataStore &d) { d.wsjtx.clients[0].st.transmitting = false; }, 0},
      {"onair_rx_p2", "onair", nullptr, T, N, 0, 1, RX, [](DataStore &d) { d.wsjtx.clients[0].st.transmitting = false; },
       0},
      {"onair_40m", "onair", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wsjtxBand(d, 7074000, "FT4", "40M"); }, 0},
      {"onair_40m_p2", "onair", nullptr, T, N, 0, 1, VARIANT, [](DataStore &d) { wsjtxBand(d, 7074000, "FT4", "40M"); },
       0},
      {"onair_msk", "onair", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { wsjtxBand(d, 50260000, "MSK144", "6M"); },
       0},
      {"decodes", "decodes", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"decodes_compact", "decodes", "{\"wsjtx\":{\"compactDecodes\":true}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"decodes_long", "decodes", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         wsjtxRows(d, {{"CQ PJ4/K1ABC", -15}, {"CQ KH6/W9XYZ/P", 2}, {"W2MXL 3D2/K1ABCD", -9}},
                   {DecodeClass::Cq, DecodeClass::Watch, DecodeClass::Me});
       },
       0},
      {"decode_call", "decode_call", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"decode_call_dim", "decode_call", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"decode_call_long", "decode_call", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) { snprintf(d.wsjtx.callingCall, sizeof d.wsjtx.callingCall, "VE3/K9ABC"); }, 0},
      {"logged", "logged", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"today", "today", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"today_p2", "today", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"logged_long", "logged", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) { snprintf(d.wsjtx.logged.call, sizeof d.wsjtx.logged.call, "KH6/W9XYZ/P"); }, 0},
      // Phase 4 (demo: N1ABC at US-1234, JA1XYZ, watched N1ABC and VP8PJ, ARES NET, CQ WW CW, 1,234 QSOs)
      {"pota", "pota", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"pota_p2", "pota", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"pota_rtty", "pota", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { spotTweak(d.pota.s[0], 280740, "RTTY"); }, 0},
      {"pota_msk", "pota", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) {
         spotTweak(d.pota.s[0], 280740, "MSK144");
         d.pota.s[0].tag[0] = 0;
       },
       0},
      {"pota_watch", "pota_watch", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"pota_watch_p2", "pota_watch", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"pota_watch_dim", "pota_watch", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"pota_watch_p2dim", "pota_watch", nullptr, T, N, 700, 1, PULSE, nullptr, 0},
      {"pota_watch_park", "pota_watch", nullptr, T, N, 0, 1, VARIANT, [](DataStore &d) { d.ev.potaWatch.park = true; }, 0},
      {"dx_spot", "dx_spot", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"dx_spot_p2", "dx_spot", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"dx_long", "dx_spot", nullptr, T, N, 0, 0, VARIANT, dxLong, 0},
      {"dx_long_p2", "dx_spot", nullptr, T, N, 0, 1, VARIANT, dxLong, 0},
      {"dx_watch", "dx_watch", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"dx_watch_p2", "dx_watch", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"dx_watch_dim", "dx_watch", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"dx_watch_p2dim", "dx_watch", nullptr, T, N, 700, 1, PULSE, nullptr, 0},
      {"net", "net", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"net_p2", "net", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"net_long", "net", NET_LONG, T, N, 0, 0, VARIANT, nullptr, 0},
      {"net_long_p2", "net", NET_LONG, T, N, 0, 1, VARIANT, nullptr, 0},
      {"net_simplex", "net", NET_SIMPLEX, T, N, 0, 0, VARIANT, nullptr, 0},
      {"net_simplex_p2", "net", NET_SIMPLEX, T, N, 0, 1, VARIANT, nullptr, 0},
      {"net_soon", "net_soon", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"net_soon_p2", "net_soon", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"net_soon_dim", "net_soon", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"net_soon_p2dim", "net_soon", nullptr, T, N, 700, 1, PULSE, nullptr, 0},
      {"contest", "contest", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"contest_live", "contest", CONTEST_LIVE, T, N, 0, 0, VARIANT, nullptr, 0},
      {"contest_long", "contest", CONTEST_LONG, T, N, 0, 0, VARIANT, nullptr, 0},
      {"contest_long_p2", "contest", CONTEST_LONG, T, N, 0, 1, VARIANT, nullptr, 0},
      {"milestone", "milestone", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"milestone_dim", "milestone", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
      {"milestone_million", "milestone", nullptr, T, N, 0, 0, VARIANT,
       [](DataStore &d) { d.ev.milestone.value = 1000000; }, 0},
      {"logbook", "logbook", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"logbook_p2", "logbook", nullptr, T, N, 0, 1, PAGE, nullptr, 0},
      {"logbook_total", "logbook", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { logbookTweak(d, DEMO_LOGBOOK_TOTAL, 0, 10000); },
       0},
      {"logbook_big", "logbook", nullptr, T, N, 0, 0, VARIANT, [](DataStore &d) { logbookTweak(d, 12345, 0, 20000); },
       0},
      // Phase 5 (demo: the two sample lines; the second scrolls)
      {"custom_text", "custom_text", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"custom_text_scroll", "custom_text", nullptr, T, N, 4000, 0, VARIANT, nullptr, 0},
      {"custom_text_scroll_mid", "custom_text", nullptr, T, N, 4000 + 1500 + 4000, 0, VARIANT, nullptr, 0},
      {"custom_text_green", "custom_text", "{\"display\":{\"theme\":\"green\"}}", T, N, 0, 0, VARIANT, nullptr, 0},
      {"anniversary", "anniversary", nullptr, T, N, 0, 0, PAGE, nullptr, 0},
      {"anniversary_dim", "anniversary", nullptr, T, N, 700, 0, PULSE, nullptr, 0},
  };
  // System screens (not in the rotation): for the frame gallery and review only, "screen": "system".
  struct SysCase {
    const char *name;
    int kind, page;
    uint32_t value;
  };
  static const SysCase sys[] = {{"sys_wifi_setup", 0, 0, 0}, {"sys_wifi_setup_p2", 0, 1, 0},
                                {"sys_no_wifi", 1, 0, 5 * 60000}, {"sys_safe_mode", 2, 0, 0},
                                {"sys_updating", 3, 0, 42},           {"sys_address", 4, 0, 0},
                                {"sys_address_p2", 4, 1, 0},          {"sys_boot_hold", 5, 0, 2000},
                                {"sys_resetting", 6, 0, 0},           {"sys_pinned", 7, 0, 1},
                                {"sys_unpinned", 7, 0, 0},            {"sys_power_reset", 8, 0, 0},
                                {"sys_wifi_failed", 9, 0, 0}};
  JsonDocument doc;
  JsonArray frames = doc["frames"].to<JsonArray>();
  for (const SysCase &c : sys) {
    SettingsStore st;
    Frame f;
    if (c.kind == 0) renderWifiSetup(f, c.page, WIFI_AP_SSID);
    else if (c.kind == 1) renderNoWifi(f, c.value);
    else if (c.kind == 2) renderSafeMode(f, st.get());
    else if (c.kind == 3) renderUpdating(f, (int)c.value);
    else if (c.kind == 4) renderAddress(f, c.page, st.get().hostname.c_str(), "192.168.1.50");
    else if (c.kind == 5) renderBootHold(f, c.value, BOOT_HOLD_MS);
    else if (c.kind == 7) renderPinNotice(f, c.value != 0);
    else if (c.kind == 8) renderPowerReset(f);
    else if (c.kind == 9) renderWifiFailed(f);
    else renderResetting(f);
    uint8_t rgb565[FRAME_RGB565_BYTES];
    frameToRgb565(f, rgb565);
    JsonObject o = frames.add<JsonObject>();
    o["name"] = c.name;
    o["screen"] = "system";
    o["main"] = false;
    o["rgb565"] = base64Encode(rgb565, sizeof rgb565);
  }
  size_t nScreens;
  const ScreenDef *const *all = allScreens(nScreens);
  std::vector<bool> covered(nScreens, false);
  for (const DumpCase &c : cases) {
    SettingsStore st;
    if (c.settingsJson) {
      const SettingsStore::ApplyResult r = st.post(c.settingsJson, strlen(c.settingsJson));
      if (!r.ok) {
        fprintf(stderr, "dump: settings rejected for %s\n", c.name);
        return 1;
      }
    }
    const ScreenDef *d = findScreen(c.screen);
    if (!d) {
      fprintf(stderr, "dump: no screen %s\n", c.screen);
      return 1;
    }
    for (size_t i = 0; i < nScreens; i++)
      if (all[i] == d) covered[i] = true;
    Clock clk;
    clk.epoch = c.epoch;
    clk.source = c.source;
    DataStore data;
    demoFeedData(data, c.epoch);
    if (c.tweak) c.tweak(data);
    ScreenCtx ctx{st.get(), clk, data, c.msInScreen, true};
    ctx.page = c.page;
    Frame f;
    f.clear();
    d->render(f, ctx);
    uint8_t rgb565[FRAME_RGB565_BYTES];
    frameToRgb565(f, rgb565);
    JsonObject o = frames.add<JsonObject>();
    o["name"] = c.name;
    o["screen"] = c.screen;
    o["main"] = c.kind == PAGE && c.page == 0;
    if (c.kind != VARIANT) o["page"] = c.page;
    if (c.kind == PULSE) o["pulse"] = true;
    if (c.kind == RX) o["rx"] = true;
    if (c.showMs) o["ms"] = c.showMs;
    o["rgb565"] = base64Encode(rgb565, sizeof rgb565);
  }
  // every page of every screen must be in the dump (the mock animates them)
  {
    SettingsStore st;
    Clock clk;
    clk.epoch = DEMO_EPOCH;
    clk.source = TimeSource::Ntp;
    DataStore data;
    demoFeedData(data, DEMO_EPOCH);
    const ScreenCtx ctx{st.get(), clk, data, 0, true};
    for (size_t i = 0; i < nScreens; i++) {
      if (all[i] == &SCREEN_BOOT) continue;
      for (int p = 0; p < screenPages(all[i], ctx); p++) {
        bool have = false;
        for (const DumpCase &c : cases) have |= c.kind == PAGE && c.page == p && !strcmp(c.screen, all[i]->id);
        if (!have) {
          fprintf(stderr, "dump: screen %s page %d has no frame; add it to the cases\n", all[i]->id, p + 1);
          return 1;
        }
      }
    }
  }
  for (size_t i = 0; i < nScreens; i++) {
    if (!covered[i]) {
      fprintf(stderr, "dump: screen %s has no frame; add it to the cases\n", all[i]->id);
      return 1;
    }
  }
  // Same fields as GET /api/screens, availability judged on the demo data (the mock is a demo).
  {
    SettingsStore st;
    Clock clk;
    clk.epoch = DEMO_EPOCH;
    clk.source = TimeSource::Ntp;
    DataStore data;
    demoFeedData(data, DEMO_EPOCH);
    const ScreenCtx ctx{st.get(), clk, data, 0, true};
    JsonArray sa = doc["screens"].to<JsonArray>();
    for (size_t i = 0; i < nScreens; i++) {
      JsonObject o = sa.add<JsonObject>();
      o["id"] = all[i]->id;
      o["title"] = all[i]->title;
      o["tier"] = (int)all[i]->tier;
      o["defaultDwell"] = all[i]->defaultDwellS;
      o["optionsSchema"] = all[i]->optionsSchema;
      o["available"] = all[i]->available(ctx);
      o["enabledByDefault"] = screenEnabledByDefault(all[i]->id);
      o["group"] = screenGroup(all[i]->id);
      o["groupTitle"] = screenGroupTitle(screenGroup(all[i]->id));
      o["interrupts"] = all[i]->alertNow != nullptr;
      o["pages"] = screenPages(all[i], ctx);
    }
  }
  std::string json;
  serializeJson(doc, json);
  json += "\n";
  if (!writeFileAtomic(out, json)) {
    fprintf(stderr, "dump: cannot write %s\n", out.c_str());
    return 1;
  }
  printf("wrote %zu frames and %zu screens to %s\n", sizeof cases / sizeof cases[0] + sizeof sys / sizeof sys[0],
         nScreens, out.c_str());
  return 0;
}

// ---------------------------------------------------------------- server
static void handleApi(const httplib::Request &req, httplib::Response &res) {
  HttpReply r;
  {
    std::lock_guard<std::mutex> lock(appMu);
    r = apiHandle(app, platform, req.method, req.path, req.body, req.get_header_value("Authorization"), millisNow());
  }
  res.status = r.status;
  for (const auto &h : r.headers) res.set_header(h.first, h.second);
  res.set_content(r.body, r.contentType);
}

static void usage() {
  printf("usage: sb-sim [--port N] [--data DIR] [--settings FILE] [--ansi] [--fixtures DIR | --relay URL]\n"
         "              [--no-wsjtx] [--dump-frames OUT.json]\n");
}

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IOLBF, 0);   // log lines show up at once, also when redirected to a file
  const std::string here = exeDir(argv[0]);
  int port = 8064;
  std::string dataDir = here + "/../data";
  settingsPath = here + "/settings.json";
  fixturesDir = here + "/../../relay/test/fixtures/board";
  std::string dumpOut;
  bool ansi = false, wsjtx = true;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--port" && more) port = atoi(argv[++i]);
    else if (a == "--data" && more) dataDir = argv[++i];
    else if (a == "--settings" && more) settingsPath = argv[++i];
    else if (a == "--dump-frames" && more) dumpOut = argv[++i];
    else if (a == "--fixtures" && more) fixturesDir = argv[++i];
    else if (a == "--relay" && more) relayBase = argv[++i];
    else if (a == "--ansi") ansi = true;
    else if (a == "--no-wsjtx") wsjtx = false;
    else {
      usage();
      return a == "-h" || a == "--help" ? 0 : 2;
    }
  }
  if (!dumpOut.empty()) return dumpFrames(dumpOut);

  char real[4096];
  if (realpath(dataDir.c_str(), real)) dataDir = real;
  if (realpath(fixturesDir.c_str(), real)) fixturesDir = real;
  while (!relayBase.empty() && relayBase.back() == '/') relayBase.pop_back();
  if (relayBase.empty() && !fileExists(fixturesDir)) fprintf(stderr, "sim: fixtures folder %s not found\n", fixturesDir.c_str());
  curl_global_init(CURL_GLOBAL_DEFAULT);
  loadSettings();
  {
    std::string lj;
    if (readFile(logbookPath(), lj) && !app.logbook.fromJson(lj.data(), lj.size())) {
      rename(logbookPath().c_str(), (logbookPath() + ".bad").c_str());
      printf("sim: %s is not usable (kept as .bad), counting from 0\n", logbookPath().c_str());
    }
    printf("sim: logbook %s: %u WSJT-X contacts added so far\n", logbookPath().c_str(), (unsigned)app.logbook.wsjtxAdded());
  }
  {
    std::lock_guard<std::mutex> lock(appMu);
    app.begin(millisNow(), true);
  }

  httplib::Server srv;
  const char *apiPattern = R"(/api/.*)";
  srv.Get(apiPattern, handleApi);
  srv.Post(apiPattern, handleApi);
  srv.Put(apiPattern, handleApi);
  srv.Delete(apiPattern, handleApi);
  srv.Patch(apiPattern, handleApi);
  srv.Options(apiPattern, handleApi);
  if (!srv.set_mount_point("/", dataDir)) {
    fprintf(stderr, "sim: setup page folder %s not found (use --data)\n", dataDir.c_str());
    return 1;
  }
  srv.set_file_extension_and_mimetype_mapping("js", "application/javascript");
  srv.set_post_routing_handler([](const httplib::Request &, httplib::Response &res) {
    if (!res.has_header("Cache-Control")) res.set_header("Cache-Control", "no-cache");
  });

  signal(SIGINT, [](int) { quitting = true; });
  std::thread render(renderLoop, ansi);
  std::thread feeder(feedLoop);
  std::thread wsjtxListener;
  if (wsjtx) wsjtxListener = std::thread(wsjtxLoop);
  std::thread stopper([&srv] {
    while (!quitting) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    srv.stop();
  });
  if (!ansi) {
    printf("W2MXL Shack Board simulator %s\n", FW_VERSION);
    printf("  setup page  http://localhost:%d/   (files from %s)\n", port, dataDir.c_str());
    printf("  settings    %s\n", settingsPath.c_str());
    if (relayBase.empty()) printf("  feeds       fixtures in %s\n", fixturesDir.c_str());
    else printf("  feeds       relay %s\n", relayBase.c_str());
    printf("  Ctrl-C to stop\n");
  }
  if (!srv.listen("127.0.0.1", port)) {
    fprintf(stderr, "sim: cannot listen on port %d (in use?)\n", port);
    quitting = true;
  }
  quitting = true;
  render.join();
  feeder.join();
  if (wsjtxListener.joinable()) wsjtxListener.join();
  stopper.join();
  curl_global_cleanup();
  return 0;
}
