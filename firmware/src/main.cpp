// W2MXL Shack Board firmware: panel, WiFi setup portal, NTP + RTC clock, settings on LittleFS, the setup page web
// server + API, OTA (relay manifest, update-now + nightly window, rollback), crash guard, relay feeds (Phase 2:
// weather, alerts, bands, space) and their screens, WSJT-X over UDP (Phase 3: ON AIR, decodes, CALLING YOU, LOGGED),
// demo mode. Everything drawn and decided lives in src/core (portable, tested natively and run by the Mac
// simulator); this file and src/hal wire it to the ESP32. Loop structure and serial commands follow the Bills Board.
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>

#include <string>

#include "config.h"
#include "core/api.h"
#include "core/app.h"
#include "core/boot_button.h"
#include "core/brightness.h"
#include "core/chime.h"
#include "core/quick_power.h"
#include "core/screens/system.h"
#include "hal/audio.h"
#include "hal/display.h"
#include "hal/fetch.h"
#include "hal/health.h"
#include "hal/memory.h"
#include "hal/net.h"
#include "hal/ota.h"
#include "hal/panel_heal.h"
#include "hal/rtc.h"
#include "hal/storage.h"
#include "hal/timekeeper.h"
#include "hal/watchdog.h"
#include "hal/web.h"
#include "hal/wsjtx_udp.h"
#include "pins.h"

#ifndef SB_DEMO
#define SB_DEMO 0   // -DSB_DEMO=1 boots straight into demo mode (pio env "demo")
#endif

// The Arduino loop task defaults to 8 KB of stack; settings validation, JSON and rendering need more headroom.
SET_LOOP_TASK_STACK_SIZE(24 * 1024);

// The App (~31 KB: settings, two DataStores, the frame) and the shown frame live in PSRAM, not in static internal RAM:
// internal RAM is for WiFi, lwIP and the task stacks. memBegin() first, so the App's JsonDocuments (settings) are
// built with the PSRAM allocator and TLS never touches internal RAM. Constructed here, during static
// initialisation (PSRAM is already on the heap then); nothing here is used by DMA or an ISR.
static App &makeApp() {
  memBegin();
  App *a = psramNew<App>();
  if (!a) abort();   // cannot happen at boot (both heaps empty); a reset is the only way on
  return *a;
}
static App &app = makeApp();
static Frame &shown = *psramNew<Frame>();   // what is on the panel now (present only on change)
static bool haveShown = false;
static uint32_t lastTickMs = 0;
static const uint32_t TICK_MS = 50;

// Serial calibration (w): full white at calLevel, never above the cap.
static bool calibrating = false;
static uint8_t calLevel = CAL_START;

// Night dimming: the target comes from the settings + clock, the fader walks the panel there over ~2 s.
// `+` / `-` outside calibration take manual control until `x`.
static BrightnessFader fader;
static bool faderStarted = false;
static bool manualBrightness = false;

// BOOT button (core/boot_button.h): a short press shows the setup page address again; held, a countdown, then the
// WiFi + page password reset (bootResetAtMs: when RESETTING has been up long enough).
static BootButton bootButton(BOOT_HOLD_MS, BOOT_SHORT_MAX_MS);
// Three quick power-cycles = Wi-Fi setup (core/quick_power.h). The count lives in NVS ("sb" / "qpc"): RTC memory
// does not survive a power loss.
static QuickPower quickPower;
static uint32_t powerResetAtMs = 0;   // WIFI RESET is up; forget the Wi-Fi at this millis()
static uint32_t bootResetAtMs = 0;
static bool addressShownAtBoot = false;

// Requests from the API, acted on in the loop after the reply has gone out.
static uint32_t rebootAtMs = 0, factoryResetAtMs = 0;
static bool updateCheckRequested = false;
static const uint32_t ACTION_DELAY_MS = 1500;

static int pct(uint8_t b) { return (b * 100 + 127) / 255; }

// ---------------------------------------------------------------- platform for core/api
static void applyRuntimeSettings(const Settings &s) {
  otaSetConfig(s.updateChannel.c_str(), s.tzRule);
}

class BoardPlatform : public Platform {
 public:
  PlatformStatus status() override {
    PlatformStatus st;
    st.wifiUp = netConnected();
    st.ssid = WiFi.SSID().c_str();
    st.ip = WiFi.localIP().toString().c_str();
    st.rssi = st.wifiUp ? WiFi.RSSI() : 0;
    st.uptimeS = healthUptimeS();
    st.heapFree = ESP.getFreeHeap();
    const MemStats m = memStats();
    st.heap.internalFree = m.internalFree;
    st.heap.internalLargest = m.internalLargest;
    st.heap.internalMin = m.internalMin;
    st.heap.psramFree = m.psramFree;
    st.heap.psramLargest = m.psramLargest;
    st.heap.tlsInPsram = memTlsInPsram();
    st.selfHealRestarts = healthSelfHealRestarts();
    st.safeMode = healthSafeMode();
    st.clock = timeNow();
    st.wsjtxListen = wsjtxUdpListen();
    st.audioOk = audioOk();
    st.audioError = audioLastError();
    st.panel = panelHealStatus(millis());
    return st;
  }
  bool saveSettings(const std::string &json) override {
    const bool ok = storageSaveSettings(json);
    if (!ok) Serial.println("settings: SAVE FAILED (storage)");
    return ok;
  }
  void requestReboot() override { rebootAtMs = millis() + ACTION_DELAY_MS; }
  void requestFactoryReset() override { factoryResetAtMs = millis() + ACTION_DELAY_MS; }
  void requestUpdateCheck() override { updateCheckRequested = true; }
  bool chimeTest(int vol) override {   // loop task (web handlers run there)
    if (!audioOk()) return false;
    Serial.printf("chime: test from the setup page (volume %d%s)\n", vol, audioPlay(ChimeKind::Test, vol) ? "" : ", busy: skipped");
    return true;
  }
  void settingsApplied(const Settings &before, const Settings &after) override {
    Serial.println("settings: saved from the setup page");
    applyRuntimeSettings(after);
    if (before.hostname != after.hostname) {
      netSetHostname(after.hostname.c_str());
      webHostnameChanged();
    }
  }
};
static BoardPlatform platform;

// BOOT held 5 s: someone at the board can always get back in. Clears only the page password (the rest of the
// settings stay); netEraseAndReboot() then forgets WiFi and reboots into the setup portal.
static uint8_t quickPowerLoad() {
  Preferences p;
  p.begin("sb", false);   // read-write: opening a missing namespace read-only logs an error
  const uint8_t v = p.isKey("qpc") ? p.getUChar("qpc", 0) : 0;
  p.end();
  return v;
}

static void quickPowerSave(uint8_t v) {
  Preferences p;
  p.begin("sb", false);
  p.putUChar("qpc", v);
  p.end();
}

static void quickPowerLoop(uint32_t now) {
  if (quickPower.update(now)) quickPowerSave(quickPower.value());
  if (powerResetAtMs && (int32_t)(now - powerResetAtMs) >= 0) {
    Serial.println("3 quick power-cycles: forgetting the saved WiFi (page password kept)");
    netEraseAndReboot();   // does not return
  }
}

static void bootHoldClearPassword() {
  static const char kClear[] = "{\"system\":{\"pagePassword\":\"\"}}";
  const SettingsStore::ApplyResult r = app.settings.post(kClear, sizeof kClear - 1);
  if (r.ok && r.changed) {
    storageSaveSettings(app.settings.toJson(SettingsJson::File));
    Serial.println("BOOT held: page password cleared (other settings kept)");
  }
}

static void loadSettings() {
  std::string json;
  bool fromTmp = false;
  if (!storageReadSettings(json, &fromTmp)) {
    Serial.println("settings: no settings.json yet, using defaults");
    storageSaveSettings(app.settings.toJson(SettingsJson::File));
    return;
  }
  const SettingsStore::LoadResult r = app.settings.load(json.data(), json.size());
  if (r.parseError) {
    Serial.printf("settings: %s is not valid JSON\n", fromTmp ? "settings.tmp" : "settings.json");
    storageQuarantineSettings(fromTmp);
    storageSaveSettings(app.settings.toJson(SettingsJson::File));
    return;
  }
  for (const SettingsError &e : r.errors)
    Serial.printf("settings: %s: %s (default used)\n", e.key.c_str(), e.msg.c_str());
  if (r.migrated) Serial.println("settings: migrated to the current version");
  if (r.needsSave || fromTmp) storageSaveSettings(app.settings.toJson(SettingsJson::File));
}

// /logbook.json: a missing file starts at 0; a bad one is kept as logbook.bad.json and the count restarts at 0.
static void loadLogbook() {
  std::string json;
  if (!storageReadLogbook(json)) return;
  if (!app.logbook.fromJson(json.data(), json.size())) {
    Serial.println("logbook: logbook.json is not usable, counting from 0");
    storageQuarantineLogbook();
  }
}

// Writes the logbook once per change (a QSO, or Dad editing his total): rare, so no rate limit is needed.
static void saveLogbookIfDirty() {
  if (!app.logbook.dirty()) return;
  app.logbook.clearDirty();
  if (!storageSaveLogbook(app.logbook.toJson())) Serial.println("logbook: SAVE FAILED (storage)");
}

// ---------------------------------------------------------------- serial
static void printHelp() {
  Serial.println("Commands:");
  Serial.println("  h          help");
  Serial.println("  s          status: screen, WiFi, time, brightness, storage");
  Serial.println("  S          health: uptime, reset reason, heap, loop gap, crash counters, safe mode");
  Serial.println("  d          toggle demo mode: every screen, fake clock, no network needed");
  Serial.println("  t          test card: 1st press first-light pattern, then 3 font pages, then off");
  Serial.println("  w          calibration: full-screen white, up to BRIGHTNESS_CAP");
  Serial.println("  + / -      brightness up / down (step 8, max = cap); pauses night dimming until x");
  Serial.println("  c          show the cap and the day/night levels");
  Serial.println("  x          exit calibration / test pattern / demo; resume automatic brightness");
  Serial.println("  i          I2C scan + RTC status");
  Serial.println("  a          play the test chime at the saved volume (ignores the chime switches)");
  Serial.println("  v          version, channel, running partition, OTA state");
  Serial.println("  u          check for a firmware update now (Enter); u! forces past the guards (Enter)");
  Serial.println("  p          restart the display now (self-heal: also every 5 min, and when the health check fails)");
  Serial.println("  I <n>      stress: n display restarts back to back (default 100, max 500), heap before/after (Enter)");
  Serial.println("  k          panel health check now (LCD_CAM running, pins routed)");
  Serial.println("  W          erase saved WiFi and reboot into the setup portal (BOOT held 5 s also clears the page password)");
  Serial.println("  R          reboot");
#ifdef SB_DEV_TOOLS
  Serial.println("  P / H      dev only: panic reset / hang the loop 40 s (watchdog + crash guard tests)");
  Serial.println("  K / J      dev only: dark panel: steal the OE pin (health check fixes it in ~2 s) / FM6126A output");
  Serial.println("             off (only the 5-min timer or p fixes it)");
#endif
}

static void printBanner() {
  Serial.println();
  Serial.println("=== W2MXL Shack Board ===");
  Serial.printf("firmware %s, build channel %s%s\n", FW_VERSION, SB_CHANNEL, SB_DEMO ? " [demo build]" : "");
  Serial.printf("flash %u MB, PSRAM %u MB, free heap %u\n", (unsigned)(ESP.getFlashChipSize() / (1024 * 1024)),
                (unsigned)(ESP.getPsramSize() / (1024 * 1024)), (unsigned)ESP.getFreeHeap());
  Serial.printf("panel %dx%d, ROTATE_180=%d, BRIGHTNESS_CAP=%u (%d%%)\n", PANEL_W, PANEL_H, (int)ROTATE_180,
                (unsigned)BRIGHTNESS_CAP, pct(BRIGHTNESS_CAP));
  printHelp();
}

static void printStatus() {
  char buf[220];
  const Settings &s = app.settings.get();
  Serial.printf("screen=%s demo=%d test=%d safe=%s brightness=%u%s (day %u, night %u)\n", app.screenId().c_str(),
                (int)app.demo(), (int)app.testPattern(), healthSafeMode() ? "ACTIVE" : "off", currentBrightness(),
                manualBrightness ? " (manual, x resumes auto)" : "", s.brightDay, s.brightNight);
  netDescribe(buf, sizeof buf);
  Serial.println(buf);
  timeDescribe(buf, sizeof buf);
  Serial.println(buf);
  storageDescribe(buf, sizeof buf);
  Serial.println(buf);
  char fb[360];
  fetchDescribe(fb, sizeof fb);
  Serial.println(fb);
  wsjtxUdpDescribe(fb, sizeof fb);
  Serial.println(fb);
  {
    DataLock lock;
    const std::string w = wsjtxStatusJson(app.settings.get(), app.data.wsjtx, millis(), wsjtxUdpListen());
    Serial.printf("wsjtx state: %s\n", w.c_str());
  }
  Serial.printf("audio: %s%s%s, volume %d, chimes %s\n", audioOk() ? "ok" : "off", *audioLastError() ? ", last error: " : "",
                audioLastError(), s.volume, s.chime ? "on" : "off");
  Serial.printf("call=%s tz=%s web=%s uptime=%us heap=%u\n", s.call.c_str(), s.tz.c_str(),
                webRunning() ? "on" : "off", (unsigned)healthUptimeS(), (unsigned)ESP.getFreeHeap());
  memDescribe(fb, sizeof fb);
  Serial.println(fb);
  healthDescribeSelfHeal(fb, sizeof fb);
  Serial.println(fb);
  panelHealDescribe(fb, sizeof fb);
  Serial.println(fb);
}

static void showCalibration() {
  setBrightnessRaw(calLevel > BRIGHTNESS_CAP ? BRIGHTNESS_CAP : calLevel);
  Frame f;
  f.clear(0xFFFFFF);
  displayPresent(f);
  haveShown = false;
  Serial.printf("brightness=%u (%d%%)\n", calLevel, pct(calLevel));
}

static void leaveOverrides() {
  if (calibrating) {
    setBrightnessCapped(BRIGHTNESS_CAP);
    Serial.printf("calibration off; brightness restored to cap %u\n", BRIGHTNESS_CAP);
  }
  calibrating = false;
  app.setTestPattern(false);
  app.setDemo(false, millis());
  fader.jumpTo(currentBrightness());   // auto dimming fades on from whatever is on the panel now
  manualBrightness = false;
  haveShown = false;
  Serial.println("back to the normal rotation, automatic brightness");
}

static void calStep(int delta) {
  if (!calibrating) {
    int v = (int)currentBrightness() + delta;
    if (v < CAL_MIN) v = CAL_MIN;
    setBrightnessCapped((uint8_t)v);
    fader.jumpTo(currentBrightness());
    manualBrightness = true;
    Serial.printf("screen brightness=%u (%d%%), cap %u (automatic day/night paused; x resumes)\n", currentBrightness(),
                  pct(currentBrightness()), BRIGHTNESS_CAP);
    return;
  }
  int v = (int)calLevel + delta;
  if (v < CAL_MIN) v = CAL_MIN;
  if (v > CAL_MAX) v = CAL_MAX;
  calLevel = (uint8_t)v;
  showCalibration();
}

static void handleLine(char *line) {   // "u", "u!" or "I <n>"
  char *arg = line + 1;
  while (*arg == ' ') arg++;
  char *end = arg + strlen(arg);
  while (end > arg && (end[-1] == ' ' || end[-1] == '\r')) *--end = 0;
  if (line[0] == 'I') {
    panelHealStress(arg);
    haveShown = false;
    return;
  }
  if (!*arg) otaRequestCheck(false);
  else if (!strcmp(arg, "!")) otaRequestCheck(true);
  else Serial.println("usage: u | u!");
}

static void handleChar(char c) {
  switch (c) {
    case 'h': case '?': printHelp(); break;
    case 's': printStatus(); break;
    case 'S': healthPrintSummary(); break;
#ifdef SB_DEV_TOOLS
    // Dev-board-only fault injection for testing the watchdog and the crash fallback (not in gift builds).
    case 'P':
      Serial.println("dev: abort() -> panic reset (counts as a crash)");
      Serial.flush();
      abort();
      break;
    case 'H':
      Serial.println("dev: hanging the loop task for 40 s (task watchdog should reset at 30 s)");
      Serial.flush();
      { const uint32_t t0 = millis(); while (millis() - t0 < 40000) { } }
      Serial.println("dev: hang ended WITHOUT a watchdog reset (unexpected)");
      break;
    case 'K':
      Serial.println("dev: OE pin taken from LCD_CAM and held high (panel dark); the health check should restart it");
      displayInjectFault(1);
      break;
    case 'J':
      Serial.println("dev: FM6126A registers rewritten with output enable OFF; expect dark until the timer or p");
      displayInjectFault(2);
      break;
#endif
    case 'd':
      if (calibrating) leaveOverrides();
      app.setDemo(!app.demo(), millis());
      haveShown = false;
      Serial.println(app.demo() ? "demo on (d again to stop)" : "demo off");
      break;
    case 't':
      if (calibrating) leaveOverrides();
      app.nextTestPage();
      haveShown = false;
      if (!app.testPattern()) Serial.println("test card off");
      else if (app.testPage() == 0)
        Serial.println("test card 1/4: first-light pattern; first three bars must be RED GREEN BLUE (t = next page, x = stop)");
      else
        Serial.printf("test card %d/4: font comparison, read it from the chair (B8 / F5 / S5 / F3, colors, R A K 8 B)\n",
                      app.testPage() + 1);
      break;
    case 'w':
      if (!calibrating) {
        calibrating = true;
        calLevel = CAL_START;
        Serial.println("calibration: full white, max = BRIGHTNESS_CAP (raise the cap only with a USB meter, < 2.5 A)");
      }
      showCalibration();
      break;
    case '+': case '=': calStep(CAL_STEP); break;
    case '-': case '_': calStep(-(int)CAL_STEP); break;
    case 'c': {
      const Settings &s = app.settings.get();
      Serial.printf("BRIGHTNESS_CAP=%u (%d%%), day=%u night=%u, current=%u (%d%%)\n", BRIGHTNESS_CAP, pct(BRIGHTNESS_CAP),
                    s.brightDay, s.brightNight, currentBrightness(), pct(currentBrightness()));
      break;
    }
    case 'x': leaveOverrides(); break;
    case 'i': {
      char buf[200];
      i2cScan(buf, sizeof buf);
      Serial.println(buf);
      timeDescribe(buf, sizeof buf);
      Serial.println(buf);
      break;
    }
    case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9': {
      // Bench: play the test chime at 10..90 without changing the saved volume.
      const int vol = (c - '0') * 10;
      if (!audioPlay(ChimeKind::Test, vol)) Serial.println("chime: audio off or busy");
      else Serial.printf("chime: test at volume %d (setting unchanged)\n", vol);
      break;
    }
    case 'A':
    case 'B':
      if (!audioDiag(c == 'A' ? 0xBF : 0xFF)) Serial.println("diag: audio off or busy");
      break;
    case 'a': {
      const int vol = app.settings.get().volume;
      if (!audioOk()) Serial.printf("audio: not working (%s)\n", audioLastError());
      else if (vol <= 0) Serial.println("chime: volume is 0 (Alerts tab), nothing to play");
      else if (!audioPlay(ChimeKind::Test, vol)) Serial.println("chime: busy, try again in a second");
      else Serial.printf("chime: test, %u ms at volume %d\n", (unsigned)chimePatternMs(ChimeKind::Test), vol);
      break;
    }
    case 'v': otaPrintInfo(); break;
    case 'p':
      panelHealRestartNow();
      haveShown = false;
      break;
    case 'k': panelHealPrintHealth(); break;
    case 'W': netEraseAndReboot(); break;
    case 'R':
      Serial.println("rebooting");
      Serial.flush();
      ESP.restart();
      break;
    case '\r': case '\n': case ' ': break;
    default: Serial.printf("unknown command '%c' (h for help)\n", c); break;
  }
}

// Single keys act immediately (the monitor sends each keystroke); 'u' and 'I' start a line that ends at Enter. Reading
// only what is available never blocks, so a host that closes the port (tools/serial_cmd.py) cannot stall the loop.
static void pollSerial() {
  static char line[16];
  static size_t len = 0;
  static bool lineMode = false;
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (!lineMode) {
      if (c == 'u' || c == 'I') {
        lineMode = true;
        len = 0;
        line[len++] = c;
        Serial.print(c);
      } else {
        handleChar(c);
      }
      continue;
    }
    if (c == '\n' || c == '\r') {
      Serial.println();
      line[len] = 0;
      lineMode = false;
      handleLine(line);
    } else if ((c == 8 || c == 127) && len > 1) {
      len--;
      Serial.print("\b \b");
    } else if (c >= 32 && len < sizeof line - 1) {
      line[len++] = c;
      Serial.print(c);
    }
  }
}

// ---------------------------------------------------------------- drawing
static void presentIfChanged() {
  if (!displayReady()) return;   // no panel object: nothing to draw, and the OTA gate must not count a screen
  if (!haveShown || memcmp(app.frame.rgb, shown.rgb, sizeof shown.rgb) != 0) {
    displayPresent(app.frame);
    memcpy(shown.rgb, app.frame.rgb, sizeof shown.rgb);
    haveShown = true;
  }
  otaNoteScreenPresented();   // rollback gate: this image has drawn a real screen
}

static void applyAutoBrightness(uint32_t now, const Clock &clock) {
  if (calibrating || manualBrightness) return;
  const uint8_t target = app.brightnessTarget(clock);
  if (!faderStarted) {   // first pass: no fade
    fader.begin(target);
    faderStarted = true;
  }
  const uint8_t v = fader.update(target, now);
  if (v != currentBrightness()) setBrightnessCapped(v);
}

static void drawFrame(uint32_t now) {
  int otaPct = 0;
  if (bootResetAtMs) app.setOverlay(Overlay::Resetting);
  else if (powerResetAtMs) app.setOverlay(Overlay::PowerReset);
  else if (bootButton.counting()) app.setOverlay(Overlay::BootHold, bootButton.heldMs());
  else if (otaUpdating(&otaPct)) app.setOverlay(Overlay::Updating, otaPct);
  else if (netPortalOpen()) app.setOverlay(Overlay::WifiSetup, netSavedNetworkFailed() ? 1 : 0);
  else if (healthSafeMode()) app.setOverlay(Overlay::SafeMode);
  else if (netDownForMs() >= NO_WIFI_AFTER_MS) app.setOverlay(Overlay::NoWifi, netDownForMs());
  else app.setOverlay(Overlay::None);
  const Clock clock = timeNow();
  {
    DataLock lock;   // the fetch task writes app.data
    app.tick(now, clock);
  }
  applyAutoBrightness(now, clock);
  presentIfChanged();
}

// Self-heal (core/self_heal.h): WiFi up but no good relay poll for 15 min, or internal RAM fragmented for 10 min.
// A clean software restart (settings are on flash; the logbook is saved first); never counted as a crash.
static void selfHeal(uint32_t now) {
  const bool busy = otaUpdating(nullptr) || otaPendingVerify() || netPortalOpen();
  const HealReason why = healthSelfHealCheck(now, netConnected(), fetchRelayFailing(), busy);
  if (why == HealReason::None) return;
  char mem[200];
  memDescribe(mem, sizeof mem);
  Serial.printf("self-heal: restarting (%s); %s\n", healReasonName(why), mem);
  saveLogbookIfDirty();
  Serial.flush();
  delay(100);
  ESP.restart();
}

static void showAddress(uint32_t now) {
  const std::string ip = WiFi.localIP().toString().c_str();
  DataLock lock;
  app.showAddress(now, app.settings.get().hostname.c_str(), ip.c_str());
  Serial.printf("panel: setup page address %s.local / %s\n", app.settings.get().hostname.c_str(), ip.c_str());
}

// BOOT button and the address screen. The address shows once WiFi first connects after power-on (not after a
// self-heal restart, which should go unnoticed) and again on each short press while connected (0.4 s after the
// release, once it is clear no second press follows). Two short presses pin the screen on the panel for an hour, or
// unpin it (App::togglePin).
static void bootButtonLoop(uint32_t now) {
  switch (bootButton.update(now, digitalRead(PIN_BOOT_BUTTON) == LOW)) {
    case BootAction::ShortPress:
      if (netConnected()) showAddress(now);
      break;
    case BootAction::DoublePress: {   // pin / unpin the screen on the panel
      DataLock lock;
      const PinChange c = app.togglePin(now);
      const ScreenDef *d = app.pinnedScreen();
      if (c == PinChange::Pinned) Serial.printf("BOOT pressed twice: pinned %s for 1 hour\n", d ? d->id : "?");
      else if (c == PinChange::Unpinned) Serial.println("BOOT pressed twice: unpinned");
      break;
    }
    case BootAction::Reset:
      Serial.println("BOOT held: resetting WiFi and the page password");
      bootResetAtMs = now + RESETTING_SHOW_MS;
      if (!bootResetAtMs) bootResetAtMs = 1;
      break;
    case BootAction::None: break;
  }
  if (bootResetAtMs && (int32_t)(now - bootResetAtMs) >= 0) {
    bootHoldClearPassword();
    netEraseAndReboot();   // does not return
  }
  if (!addressShownAtBoot && netConnected() && !netPortalOpen()) {
    addressShownAtBoot = true;
    if (!healthBootAfterSelfHeal()) showAddress(now);
  }
}

static void runPendingActions(uint32_t now) {
  if (updateCheckRequested) {
    updateCheckRequested = false;
    otaRequestCheck(false);
  }
  if (factoryResetAtMs && (int32_t)(now - factoryResetAtMs) >= 0) {
    Serial.println("factory reset: erasing settings and WiFi, rebooting into the setup portal");
    storageEraseSettings();
    storageEraseLogbook();
    netEraseAndReboot();   // does not return
  }
  if (rebootAtMs && (int32_t)(now - rebootAtMs) >= 0) {
    Serial.println("rebooting (requested from the setup page)");
    Serial.flush();
    ESP.restart();
  }
}

// ---------------------------------------------------------------- Arduino
void setup() {
  audioAmpOff();   // amp enable LOW before anything slow: no hiss or pop from the speaker while booting
  Serial.begin(115200);
  healthBegin();   // classify this boot's reset reason and update the crash record (RTC memory) right away
  wdtBegin();      // 30 s task watchdog; this (loop) task is subscribed, the OTA task subscribes itself
  delay(1500);     // give the USB-CDC host a moment to attach so the banner is seen
  printBanner();
  healthLogBoot();
  memLogBoot();    // mbedTLS + JSON in PSRAM (installed during static init, before the App); heap figures

  // No panel is no reason to stop: WiFi, the setup page and OTA keep working, so a fix can still arrive. The panel
  // self-heal tries to build one again (health check: "no panel").
  if (!displayBegin()) Serial.println("ERROR: display init failed (DMA buffer allocation?) - continuing without the panel");
  panelHealBegin(healthSafeMode());   // one test restart before this image can validate, then a health check

  storageBegin();
  loadSettings();
  loadLogbook();
  const Settings &s = app.settings.get();
  Serial.printf("station %s, tz %s, hostname %s.local, update channel %s\n", s.call.c_str(), s.tz.c_str(),
                s.hostname.c_str(), s.updateChannel.c_str());

  timeBegin();              // RTC -> system clock if its time is valid
  audioBegin();             // ES8311 on the same I2C bus; a missing codec only disables the chimes
  chimeBind(&app.settings, audioPlay);
  pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);
  netBegin(s.hostname.c_str());
  if (quickPower.begin(quickPowerLoad(), healthResetReason())) {
    Serial.println("3 quick power-cycles in a row: WIFI RESET, then the setup portal");
    powerResetAtMs = millis() + POWER_RESET_SHOW_MS;
  }
  applyRuntimeSettings(s);
  otaBegin();               // rollback gate + nightly / update-now task
  webBegin(&app, &platform);
  fetchBegin(&app);         // relay feeds on core 0 (polls once WiFi is up)
  wsjtxUdpBegin();          // WSJT-X UDP queue (the listener starts in the loop once WiFi is up)

  // The power-on greeting plays first (not in safe mode, not after a self-heal restart: that one should go unnoticed).
  app.begin(millis(), !healthSafeMode() && !healthBootAfterSelfHeal());
  if (SB_DEMO && !healthSafeMode()) app.setDemo(true, millis());
  drawFrame(millis());
}

void loop() {
  wdtFeed();
  wdtSupervise();   // aborts if the OTA task has been stuck in a network call too long
  const uint32_t now = millis();
  healthLoop(now);
  pollSerial();
  netLoop();
  bootButtonLoop(now);
  quickPowerLoop(now);
  if (netConnected()) timeStartNtp();
  timeLoop();
  {
    DataLock lock;   // API handlers read app.data and may change app.settings
    webLoop();
  }
  wsjtxUdpLoop(app);   // WSJT-X datagrams -> core, under the data lock
  saveLogbookIfDirty();
  runPendingActions(now);
  selfHeal(now);
  if (!calibrating && now - lastTickMs >= TICK_MS) {
    lastTickMs = now;
    drawFrame(now);
  }
  // Panel self-heal (hal/panel_heal.h), after this pass's frame is on the panel so a restart redraws the current
  // screen. The display keeps its own copy of the last frame; haveShown = false redraws from the App as well.
  PanelHealBlocks blocks;
  blocks.animating = app.greetingPlaying();
  blocks.otaBusy = otaUpdating(nullptr);
  blocks.safeMode = healthSafeMode();
  if (panelHealLoop(millis(), blocks)) haveShown = false;
  delay(5);
}
