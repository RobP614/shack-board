// W2MXL Shack Board simulator for the Mac. It runs the firmware's portable core (src/core: settings, screens,
// rotation, demo, the HTTP API) against the real clock and serves the setup page from firmware/data/ plus the same
// /api/* the board answers (core/api.cpp), on http://localhost:8064. The web app's live preview polls /api/frame,
// so what it shows is exactly what the panel would show.
//
//   ./sb-sim                          serve (settings kept in firmware/sim/settings.json)
//   ./sb-sim --ansi                   also draw the panel in the terminal (24-bit color)
//   ./sb-sim --port 8080 --data DIR --settings FILE
//   ./sb-sim --dump-frames OUT.json   write the web mock's preview frames and exit
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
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

static App app;
static std::mutex appMu;   // the render thread and the HTTP worker threads share `app`
static std::string settingsPath;
static std::atomic<bool> quitting{false};
static std::atomic<uint32_t> pendingRestartMs{0};
static std::atomic<bool> pendingFactoryReset{false};
static const auto t0 = std::chrono::steady_clock::now();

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
          app.settings.resetDefaults();
          printf("sim: factory reset done (the board would also forget WiFi and open its setup portal)\n");
        }
        app.setDemo(false, now);
        app.setTestPattern(false);
        app.begin(now, true);
      }
      app.tick(now, wallClock());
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
struct DumpCase {
  const char *name;
  const char *screen;
  const char *settingsJson;   // POSTed onto the defaults (nullptr = defaults)
  int64_t epoch;
  TimeSource source;
  uint32_t msInScreen;
};

static int dumpFrames(const std::string &out) {
  static const int64_t SUMMER = 1782938040;   // 2026-07-01 20:34 UTC = 4:34P EDT
  static const DumpCase cases[] = {
      {"clock", "clock", nullptr, DEMO_EPOCH, TimeSource::Ntp, 0},
      {"clock_24h", "clock", "{\"station\":{\"clock24\":true}}", DEMO_EPOCH, TimeSource::Ntp, 0},
      {"clock_local", "clock", "{\"station\":{\"bigTime\":\"local\"}}", DEMO_EPOCH, TimeSource::Ntp, 0},
      {"clock_local_24h", "clock", "{\"station\":{\"bigTime\":\"local\",\"clock24\":true}}", DEMO_EPOCH, TimeSource::Ntp, 0},
      {"clock_green", "clock", "{\"display\":{\"theme\":\"green\"}}", DEMO_EPOCH, TimeSource::Ntp, 0},
      {"clock_white", "clock", "{\"display\":{\"theme\":\"white\"}}", DEMO_EPOCH, TimeSource::Ntp, 0},
      {"clock_summer", "clock", nullptr, SUMMER, TimeSource::Ntp, 0},
      {"clock_notime", "clock", nullptr, DEMO_EPOCH, TimeSource::None, 0},
      {"boot_0", "boot", nullptr, DEMO_EPOCH, TimeSource::Ntp, 0},
      {"boot_1", "boot", nullptr, DEMO_EPOCH, TimeSource::Ntp, 900},
      {"boot_2", "boot", nullptr, DEMO_EPOCH, TimeSource::Ntp, 1800},
      {"test", "test", nullptr, DEMO_EPOCH, TimeSource::Ntp, 0},
  };
  JsonDocument doc;
  JsonArray frames = doc["frames"].to<JsonArray>();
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
    Clock clk;
    clk.epoch = c.epoch;
    clk.source = c.source;
    DataStore data;
    const ScreenCtx ctx{st.get(), clk, data, c.msInScreen, false};
    Frame f;
    f.clear();
    d->render(f, ctx);
    uint8_t rgb565[FRAME_RGB565_BYTES];
    frameToRgb565(f, rgb565);
    JsonObject o = frames.add<JsonObject>();
    o["name"] = c.name;
    o["screen"] = c.screen;
    o["rgb565"] = base64Encode(rgb565, sizeof rgb565);
  }
  std::string json;
  serializeJson(doc, json);
  json += "\n";
  if (!writeFileAtomic(out, json)) {
    fprintf(stderr, "dump: cannot write %s\n", out.c_str());
    return 1;
  }
  printf("wrote %zu frames to %s\n", sizeof cases / sizeof cases[0], out.c_str());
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
  printf("usage: sb-sim [--port N] [--data DIR] [--settings FILE] [--ansi] [--dump-frames OUT.json]\n");
}

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IOLBF, 0);   // log lines show up at once, also when redirected to a file
  const std::string here = exeDir(argv[0]);
  int port = 8064;
  std::string dataDir = here + "/../data";
  settingsPath = here + "/settings.json";
  std::string dumpOut;
  bool ansi = false;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--port" && more) port = atoi(argv[++i]);
    else if (a == "--data" && more) dataDir = argv[++i];
    else if (a == "--settings" && more) settingsPath = argv[++i];
    else if (a == "--dump-frames" && more) dumpOut = argv[++i];
    else if (a == "--ansi") ansi = true;
    else {
      usage();
      return a == "-h" || a == "--help" ? 0 : 2;
    }
  }
  if (!dumpOut.empty()) return dumpFrames(dumpOut);

  char real[4096];
  if (realpath(dataDir.c_str(), real)) dataDir = real;
  loadSettings();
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
  std::thread stopper([&srv] {
    while (!quitting) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    srv.stop();
  });
  if (!ansi) {
    printf("W2MXL Shack Board simulator %s\n", FW_VERSION);
    printf("  setup page  http://localhost:%d/   (files from %s)\n", port, dataDir.c_str());
    printf("  settings    %s\n", settingsPath.c_str());
    printf("  Ctrl-C to stop\n");
  }
  if (!srv.listen("127.0.0.1", port)) {
    fprintf(stderr, "sim: cannot listen on port %d (in use?)\n", port);
    quitting = true;
  }
  quitting = true;
  render.join();
  stopper.join();
  return 0;
}
