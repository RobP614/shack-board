#pragma once
// Settings (ARCHITECTURE section 3): one JSON document, validated against the schema generated from
// firmware/webdev/schema.json (schema_gen.*), plus a typed view (Settings) the screens read.
//
// The JSON document is the source of truth and keeps every key it was given: unknown keys and sections survive
// load/save (forward compatibility). Validation of one key never touches the others.
//   load    : parse error -> defaults (caller renames the file to settings.bad.json); bad key -> its default
//   post    : deep-merge into the current settings; ALL-OR-NOTHING: any bad key -> nothing applied
//   restore : deep-merge; bad keys keep their current value and are reported
// Secrets (schema type "secret", plus logbook.qrzKey): GET shows "set"/""; a posted "set" keeps the old value,
// "" clears it, anything else replaces it. Backups omit them.
#include <ArduinoJson.h>
#include "json_alloc.h"
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "timeutil.h"

// 2: alerts.chimeNightMute folded into display.quietAlerts. 3: display.scrollSpeed 1-10 became 1-5 (halved, rounded
// up); display.customText keeps its first 5 lines. 4: quiet hours (display.quietStart / quietEnd / quietAlerts) became
// the silent hours for chimes only (alerts.silentStart / silentEnd; quietAlerts "chime" = silent hours off).
constexpr int SETTINGS_VERSION = 5;

enum class Theme : uint8_t { Amber, Green, White };
enum class BigTime : uint8_t { Utc, Local };
enum class ClockStyle : uint8_t { Callsign, Big };   // display.clockStyle: v2 clock / clock_big
// location.nwsLevel: the NWS notices shown on the severe weather screen. Only warnings and watches interrupt.
enum class NwsLevel : uint8_t { Warnings, Watches, All };
enum class Units : uint8_t { Us, Si };   // location.units: Fahrenheit + mph / Celsius + km/h
uint32_t themeColor(Theme t);   // primary text color: amber 255,150,0 / green 0,210,70 / white 230,230,230

struct NetCfg {   // nets.list[]: one regular net (time is local)
  std::string name, day = "daily";   // day: daily|mon..sun
  int timeMin = 19 * 60;             // minutes after local midnight
  std::string freq, offset = "none", tone;   // freq in MHz as typed; offset none|+|-; tone optional ("100.0")
};
struct OwnContest {   // contests.own[]: UTC "YYYY-MM-DDTHH:MMZ"
  std::string name, start, end;
};

struct ScreenCfg {
  std::string id;
  bool enabled = true;
  int order = 0;
  int dwell = 8;
};

// Typed, validated view of the document (rebuilt after every change).
struct Settings {
  std::string call = "W2MXL";
  std::vector<std::string> prevCalls;
  std::string licensedDate = "1969-01-01";
  int licensedYear = 1969;
  std::string name, grid;
  std::string tz = "America/New_York";
  TzRule tzRule;
  bool clock24 = false;
  BigTime bigTime = BigTime::Utc;
  std::string hostname = "w2mxl";
  // location: lat/lon typed in, else the center of station.grid. haveLocation = false when neither is set.
  bool haveLocation = false, locationFromGrid = false;
  double lat = 0, lon = 0;
  Units units = Units::Us;
  bool nwsAlerts = true;
  NwsLevel nwsLevel = NwsLevel::All;   // which NWS notices the severe screen shows
  int imagingCloudMax = 15;   // 30 before 2026-12-20 (saved files keep theirs)
  // alerts
  int kThreshold = 5;
  char flareClass = 'M';   // 'C' 'M' 'X'
  // wsjtx (SPEC section 4): UDP from WSJT-X, multicast group addr:port, or unicast to the board on port
  bool wsjtxEnabled = true, wsjtxUnicast = false;
  std::string wsjtxAddr = "224.0.0.1";
  int wsjtxPort = 2237;
  std::string highlightCall;   // treated like station.call (yellow, CALLING YOU)
  std::vector<std::string> watchCalls, watchDxcc, watchGrids;   // magenta: call, call prefix, grid field/square
  bool compactDecodes = false;  // decodes screen: v1 four-line S5 view instead of the callsign view
  // alerts: chimes (the speaker work is a later step; these are read when it exists)
  bool chime = true;
  int volume = 50;   // 0-100
  bool chimeCalling = false, chimeWatch = true, chimeNet = true, chimeSevere = true, chimeMilestone = true;
  bool chimeSpace = false;
  // alerts.silentStart..silentEnd (local, may cross midnight; start == end = never): no chimes. Screens are not affected.
  int silentStartMin = 22 * 60, silentEndMin = 7 * 60;
  // logbook: the board counts on its own (source "manual"); WSJT-X-logged QSOs are added on top of startTotal
  std::string logbookSource = "manual";
  int startTotal = 0, startConfirmed = 0, milestone = 10000;
  bool showConfirmed = true, countWsjtx = true;
  std::string qrzKey;   // secret, unused until QRZ support
  // spots (POTA + DX cluster)
  bool potaEnabled = false, dxEnabled = false, hideRbn = false;   // off when new (owner decision 2026-12-20)
  std::vector<int> spotBands = {40, 30, 20, 17, 15, 12, 10};   // meters
  bool spotModeCw = true, spotModeSsb = true, spotModeData = true;
  std::vector<std::string> potaWatch, dxWatchDxcc;   // park refs; call prefixes (calls: wsjtx.watchCalls)
  int maxSpotAgeMin = 15;
  // nets and contests
  std::vector<NetCfg> nets;
  int netAlertMin = 5;   // 0 = no warning
  bool contestsBuiltin = true;
  std::vector<OwnContest> ownContests;
  std::vector<ScreenCfg> screens;   // document order; unknown ids included (rotation ignores them)
  uint8_t brightDay = 90, brightNight = 38;
  Theme theme = Theme::Amber;
  ClockStyle clockStyle = ClockStyle::Callsign;
  int scrollSpeed = 3;   // 1-5: custom text moves 4 px/s per step (screens/views.h SCROLL_PX_PER_STEP)
  std::vector<std::string> customText;
  std::string updateChannel = "stable";
  std::string pagePassword;
  const ScreenCfg *screen(const char *id) const;
};

// True when the local time (station.tz) is inside the silent hours (alerts.silentStart..silentEnd, which may cross
// midnight; start == end = never). An unknown time (`haveTime` false) is never silent.
bool silentHoursAt(const Settings &s, bool haveTime, int64_t epoch);

struct SettingsError {
  std::string key;   // dotted path: "station.call", "screens[3].dwell"; "" = the whole body
  std::string msg;   // plain English for the setup page
};
using SettingsErrors = std::vector<SettingsError>;

enum class SettingsJson : uint8_t { File, Masked, Backup };

class SettingsStore {
 public:
  SettingsStore();

  struct LoadResult {
    bool parseError = false;   // file was not a JSON object: defaults in use, rename the file
    bool migrated = false;
    bool needsSave = false;    // the stored file differs from the normalised settings (missing keys, fixes)
    SettingsErrors errors;
  };
  LoadResult load(const char *json, size_t len);
  void resetDefaults();

  struct ApplyResult {
    bool ok = false;           // post: true when applied; restore: true when every key was valid
    bool changed = false;      // the document changed (caller saves it)
    SettingsErrors errors;
  };
  ApplyResult post(const char *json, size_t len);
  ApplyResult restore(const char *json, size_t len);

  std::string toJson(SettingsJson mode) const;
  const Settings &get() const { return s_; }
  const JsonDocument &doc() const { return doc_; }

 private:
  ApplyResult apply(const char *json, size_t len, bool atomic);
  void rebuild();
  JsonDocument doc_{jsonAllocator()};
  Settings s_;
};

// Which settings file to load at boot. Saves write settings.tmp and rename it over settings.json; if that rename
// fails the HAL removes settings.json and renames again, so a power cut in between leaves only settings.tmp, which is
// then the newest complete copy. When both exist, settings.json wins (a leftover tmp may be half-written).
enum class SettingsFile : uint8_t { None, Main, Tmp };
SettingsFile settingsFileToLoad(bool mainExists, bool tmpExists);

// The default document (every schema key, every registered screen).
void settingsDefaults(JsonDocument &out);

// Migrations, exposed for tests. Step i upgrades version from[i] -> from[i]+1. Returns true if anything ran.
struct SettingsMigration {
  int from;
  void (*run)(JsonObject root);
};
bool migrateSettings(JsonDocument &doc, const SettingsMigration *steps, size_t n, int current);

// Validates `cand` in place: each bad key is replaced by the value at the same path in `fallback` (or the default).
// Exposed for tests.
void normalizeSettings(JsonDocument &cand, const JsonDocument &fallback, SettingsErrors &errs);
