#pragma once
// v2 screens (docs/LEGIBILITY.md, tools/mockups/v2.py). Each screen is split into build (data + settings + clock ->
// the strings and colors to show, already measured to fit) and draw (pixels: a line-by-line port of the matching
// function in v2.py, one call per page). The golden tests draw v2.py's inputs and compare with its frames; the build
// functions are tested on their own, including the fallbacks for text that does not fit.
#include <stdint.h>

#include "../astro.h"
#include "../colors.h"
#include "../icons_gen.h"
#include "../wsjtx.h"
#include "registry.h"

// ---- the two layout grids (v2.py ROW, VAL_Y, SUB_Y) ----
constexpr int ROW0 = 1, ROW1 = 12, ROW2 = 23;   // text grid: three B8 rows; a header bar (y 0-9) may sit behind ROW0
constexpr int VAL_Y = 11, SUB_Y = 24;           // value grid: B12 value y 11-22, B8 line y 24-31
constexpr int TEXT_W = 62;                      // x 1..62: 1 px clear of both edges
constexpr uint32_t PULSE_ON_MS = 600, PULSE_PERIOD_MS = 1000;   // alerts pulse full <-> 35 % at 1 Hz ...
constexpr uint32_t PULSE_FOR_MS = 10000;                        // ... for their first 10 s on screen, then steady

// ---- shared helpers ----
bool ctxLocation(const ScreenCtx &c, double &lat, double &lon);   // demo mode falls back to the FN20 square center
struct LocalDay {
  int64_t start = 0, end = 0;
};
LocalDay localDay(const TzRule &tz, int64_t epoch, int addDays = 0);   // [start, end) of the local day (+ addDays)
SunDay sunDayCached(const LocalDay &d, double lat, double lon);       // small cache: screens redraw every 50 ms
void fmtLocal(const Settings &s, int64_t epoch, char *out, size_t n);   // "7:42P" / "19:42" in station.tz
void fmtLocalLong(const Settings &s, int64_t epoch, char *out, size_t n);   // "6:00 PM" / "18:00"
const Icon *findIcon(const Icon *table, size_t n, const char *name);
void drawIcon(Frame &f, const Icon *icon, int x, int y, int scale = 1);   // v2.py icon()
void drawBar(Frame &f, uint32_t color);                                   // v2.py bar(): y 0-9, full width
// v2.py moon_disc(): d x d disc at (x, y), illuminated fraction 0..1; the unlit part dark grey.
void drawMoonDisc(Frame &f, int x, int y, double frac, bool waxing, int d, bool south);
// First candidate that fits maxW px in B8 (the documented abbreviations, most complete first); if none does, the
// last one cut to fit with fitText. Returns the index used (n = cut).
int pickFit(const char *const *candidates, int n, char *out, size_t outN, int maxW = TEXT_W);
bool pulseBright(uint32_t msInScreen);   // false during the dim 400 ms of each second in the first 10 s
void auroraText(Aurora a, char *out, size_t n, uint32_t &color);   // "AURORA LOW", "NO AURORA", "AURORA HI", ...

// ---- clock (v2.py clock / clock_big) ----
struct ClockView {
  bool big = false;                        // display.clockStyle "big": clock_big
  char call[16] = "", time[8] = "", label[8] = "", sub[20] = "";
  uint32_t primary = 0;
  // page 2 (v2.py clock_date, both styles; only with a valid time): the local date on the bar, the time in B12 with
  // the callsign style's label, below it the UTC date when it is not the local date, else the callsign style's line
  int pages = 1;
  char date[16] = "", dateLabel[8] = "", dateSub[20] = "";
};
void buildClock(const ScreenCtx &c, ClockView &v);
void drawClock(Frame &f, const ClockView &v, int page = 0);

// ---- boot (v2.py boot_stage / boot_end) ----
void drawBootStage(Frame &f, const char *const *calls, int n, int stage, uint32_t primary);
void drawBootEnd(Frame &f, const char *call, int year, uint32_t primary);

// ---- weather_now (2 pages: wind or wind + gusts; feels-like or humidity) ----
struct WeatherNowView {
  const char *icon = "cloudy";   // v2.py ICON_KINDS
  char temp[8] = "", unit[2] = "F", wind[24] = "", rh[16] = "";   // rh: "FEELS 27" or "HUMID 71%"
};
bool buildWeatherNow(const ScreenCtx &c, WeatherNowView &v);
void drawWeatherNow(Frame &f, const WeatherNowView &v, int page);

// ---- forecast ----
struct ForecastDay {
  char dow[4] = "", hi[6] = "", lo[6] = "", pop[6] = "--";   // pop: chance of precipitation, "80%"
  const char *kind = "cloudy";
};
struct ForecastView {
  int n = 0;
  ForecastDay day[3];
  bool havePop = false;   // any day has a chance of precipitation: page 2
};
bool buildForecast(const ScreenCtx &c, ForecastView &v);
void drawForecast(Frame &f, const ForecastView &v, int page = 0);

// ---- sun_moon (2 pages: rise / set / grayline, moon) ----
struct SunMoonView {
  char rise[12] = "", set[12] = "", gray[12] = "", pct[8] = "", word[8] = "";
  double frac = 0;
  bool waxing = true, south = false;
  uint32_t primary = COLOR_AMBER;   // display.theme: the SET label
};
bool buildSunMoon(const ScreenCtx &c, SunMoonView &v);
void drawSunMoon(Frame &f, const SunMoonView &v, int page);

// ---- night_sky (2 pages: cloud + dark, moon + aurora) ----
struct NightSkyView {
  int go = -1;   // 1 GO, 0 NO IMAGING, -1 no cloud data (never GO)
  // cloud: "CLEAR 23-03" / "TOO CLOUDY" (hourly data in the dark), else "CLOUD 13%" / "CLOUD --" (the average)
  // moon: page 2's bar; event: moonrise / moonset in tonight's dark hours ("SETS 9:14P", "RISES 1:05A", "STAYS UP")
  char cloud[16] = "", dark[20] = "", moon[16] = "", event[20] = "", aurora[20] = "";
  uint32_t cloudColor = 0, auroraColor = 0;
};
// Clear hours in [darkStart, darkEnd): the hourly cloud values (hourly.cloud, else night.cloud) of the hours that
// overlap darkness; an hour is clear at or below maxCloud. known = at least one of those hours has a value. The
// longest run of clear hours: runStart / runEnd are the bounds of its first and last hour (not clipped to the dark).
struct ClearHours {
  bool known = false;
  int clear = 0;
  int64_t runStart = 0, runEnd = 0;
};
ClearHours clearHours(const WxData &w, int64_t darkStart, int64_t darkEnd, int maxCloud);
MoonDay moonDayCached(const LocalDay &d, double lat, double lon);
// Tonight's cloud cover during astronomical darkness (-1 = unknown): the hourly values from the relay that overlap
// [darkStart, darkEnd]; the relay's whole-night average when none overlap; unknown when that is null too.
int nightCloudPercent(const WxData &w, int64_t darkStart, int64_t darkEnd);
bool buildNightSky(const ScreenCtx &c, NightSkyView &v);
void drawNightSky(Frame &f, const NightSkyView &v, int page);
// The first moonrise or moonset in [from, to): epoch in `at`, rising or not; false = none (then `up`: the moon is
// above the horizon in the middle of the window).
bool moonEventIn(const Settings &s, double lat, double lon, int64_t from, int64_t to, int64_t &at, bool &rising,
                 bool &up);

// ---- bands (2 pages, the rating for now: day or night by the sun at the station) ----
struct BandsView {
  char sfi[6] = "--", k[4] = "-";
  bool day = true;
  char rating[BAND_ROWS] = {0, 0, 0, 0};   // 'G' 'F' 'P' or 0
};
bool bandsDaytime(const ScreenCtx &c);   // sun above the horizon at the station; no location: 06:00-17:59 local
bool buildBands(const ScreenCtx &c, BandsView &v);
void drawBands(Frame &f, const BandsView &v, int page);

// ---- severe (2 pages per alert: event, until; pulsing side rails) ----
constexpr int SEVERE_TEXT_W = 58;   // between the 2-px rails, 1 px clear of each
struct SevereView {
  int nEvent = 0, nWhen = 0;
  char event[3][32] = {}, when[3][16] = {};
  uint32_t color = 0;
  bool bright = true;
};
int activeAlerts(const ScreenCtx &c, const WxAlert *out[3]);   // not expired, most severe first
// v2.py wrap() + event_rows(): words abbreviated by the NWS table, greedy wrap at maxW px; more than 3 rows keeps
// the first two and the row with the event type (WARNING, WATCH, ...). Returns the row count.
int wrapEvent(const char *s, char lines[3][32], int maxW = SEVERE_TEXT_W);
bool buildSevere(const ScreenCtx &c, SevereView &v, int page);
void drawSevere(Frame &f, const SevereView &v, int page);

// ---- space (2 pages: Kp + G level, flare + aurora; page 1's bar pulses) ----
struct SpaceView {
  char kp[12] = "", g[4] = "", word[12] = "", flare[16] = "", aurora[20] = "";
  uint32_t color = 0, bar = 0, auroraColor = 0;
  bool bright = true;
};
bool spaceAlertActive(const Settings &s, const SpaceData &d);   // Kp >= kThreshold or X-ray >= flareClass
bool buildSpace(const ScreenCtx &c, SpaceView &v);
void drawSpace(Frame &f, const SpaceView &v, int page);

// ---- WSJT-X (v2.py onair, decodes, decodes_compact, decode_call, logged) ----
constexpr int ONAIR_X0 = 4, ONAIR_X1 = 59;   // v2.py spread(..., 4, 59): frequency left, mode / band right
struct OnAirView {
  char freq[12] = "", word[2][12] = {"", ""};   // word[0] mode (green, page 1), word[1] band (teal, page 2)
  int pages = 1;                                  // 1 when the dial frequency is outside the band table
  bool tx = true;                                 // transmitting: full red banner; receiving between slots: 35 %
  bool bright = true;                             // page 1's banner pulses for the first 10 s of a transmit session
                                                  // (transmitting only)
  uint32_t primary = COLOR_AMBER;                 // display.theme: the frequency
};
bool buildOnAir(const ScreenCtx &c, OnAirView &v);
void drawOnAir(Frame &f, const OnAirView &v, int page);

// The WSJT-X client the screens follow (demo mode: the fixture's, whatever its age).
const WsjtxClient *wsjtxClientFor(const ScreenCtx &c);

struct DecodeLine {
  char call[16] = "", snr[6] = "";
  DecodeClass cls = DecodeClass::Cq;
};
struct DecodesView {
  int n = 0;
  DecodeLine line[3];   // oldest first: newest at the bottom
};
// Callsign view rows: fresh decodes on the current band from distinct stations that are calling him (all of them
// first), on the watch list, then CQs; newest wins; shown oldest first. Returns the count (0-3).
int decodeRows(const ScreenCtx &c, const WsjtxDecodeRow *out[3]);
bool buildDecodes(const ScreenCtx &c, DecodesView &v);
void drawDecodes(Frame &f, const DecodesView &v);

struct CompactView {
  char head[16] = "";   // "FT8 20M"
  bool tx = false;
  int n = 0;
  char text[4][40] = {};
  DecodeClass cls[4] = {};
  uint32_t primary = COLOR_AMBER;   // display.theme: the header
};
int compactRows(const ScreenCtx &c, const WsjtxDecodeRow *out[4]);   // the last four fresh decodes, oldest first
bool buildCompact(const ScreenCtx &c, CompactView &v);
void drawCompact(Frame &f, const CompactView &v);
// Drops whole words from the end until `s` fits maxW px in `font` (then glyphs, if one word is still too wide).
void fitWords(const char *s, char *out, size_t n, int maxW, const Font &font);

struct CallView {
  char call[16] = "";
  bool bright = true;
};
void drawDecodeCall(Frame &f, const CallView &v);   // CALLING YOU: yellow
void drawLogged(Frame &f, const char *call);        // LOGGED: green, steady

// ---- Phase 4 shared (v2.py STAR, picto, watch_bar, freq_mode, name_rows, freq_line) ----
// How long an alert stays up once it is on the panel: its dwell stretched over its pages (rotation.h).
uint32_t alertShowMs(const ScreenDef &def, const ScreenCtx &c);
void drawStar(Frame &f, int x, int y, uint32_t color);   // v2.py STAR: 14x10, every stroke >= 2 px
// v2.py watch_bar(): magenta 35 % bar (dimmed again for the off half of the pulse), `left` at x 1, `right` ending at
// x 62, the star centred in the gap; under 16 px of gap the right word drops, never the star.
void drawWatchBar(Frame &f, const char *left, const char *right, bool on);
// v2.py freq_mode(): frequency (`primary`, the theme color) + mode (white) spread over x 4..59; too wide: x 1..62 with a
// 3 px gap; then the mode without its trailing digits (MSK144 -> MSK); then the frequency alone, centred. Empty mode:
// centred.
void drawFreqMode(Frame &f, const char *freq, const char *mode, int y, uint32_t primary = COLOR_AMBER);
// v2.py name_rows(): upper case, at most two rows of maxW px by words; a word wider than a row is cut at a glyph.
// Returns 1 or 2 (an empty name is one empty row).
int nameRows(const char *name, char rows[2][24], int maxW = TEXT_W);
// v2.py freq_line(): "146.940 -": frequency in `primary` (the theme color), repeater offset white, centred together.
void drawFreqLine(Frame &f, const char *freq, const char *offset, int y, uint32_t primary = COLOR_AMBER);
void fmtThousands(uint32_t n, char *out, size_t sz);   // 9842 -> "9,842"

// ---- pota (tier 2) and pota_watch (tier 1) ----
enum class WatchHit : uint8_t { None, Call, Park };   // which item of a watched POTA spot matched (magenta)
struct PotaView {
  char ref[12] = "", call[16] = "", st[6] = "", freq[12] = "", mode[8] = "";
  WatchHit watch = WatchHit::None;   // None: the tier-2 screen; Call / Park: the watch alert
  bool bright = true;                // the watch bar's pulse
  uint32_t primary = COLOR_AMBER;    // display.theme: the frequency
};
void potaViewFrom(const Spot &s, PotaView &v);
bool buildPota(const ScreenCtx &c, PotaView &v, bool alert);
void drawPota(Frame &f, const PotaView &v, int page);   // page 1: activator, page 2: park

// ---- dx_spot (tier 2) and dx_watch (tier 1) ----
struct DxView {
  char call[16] = "", country[16] = "", freq[12] = "", mode[8] = "", age[16] = "", band[6] = "";
  bool watch = false, bright = true;
  uint32_t primary = COLOR_AMBER;   // display.theme: the frequency
};
void dxViewFrom(const Spot &s, int64_t now, DxView &v);
bool buildDx(const ScreenCtx &c, DxView &v, bool alert);
void drawDx(Frame &f, const DxView &v, int page);   // page 1: call + freq / mode, page 2: country + age

// ---- net (tier 3) and net_soon (tier 1) ----
struct NetView {
  int nRows = 1;
  char rows[2][24] = {};   // the name (name_rows)
  char day[8] = "";        // TODAY / TMRW / MON..SUN ("" for net_soon: the bar says NET SOON)
  char when[16] = "";      // "8:00 PM", "20:00", "IN 45 MIN", "ON NOW"; net_soon "IN 5 MIN" / "STARTING"
  char freq[12] = "", offset[2] = "", tone[12] = "";   // "146.940", "-", "PL 100.0"
  bool alert = false, bright = true;
  uint32_t primary = COLOR_AMBER;   // display.theme: the frequency
};
int netPages(const NetView &v);   // 2, or 1 when page 2 would be empty (one-row name, no frequency, no tone)
bool buildNet(const ScreenCtx &c, NetView &v);
bool buildNetSoon(const ScreenCtx &c, NetView &v);
void drawNet(Frame &f, const NetView &v, int page);

// ---- contest (tier 3, off by default) ----
struct ContestView {
  int nRows = 1;
  char rows[2][24] = {};
  char when[16] = "";   // schedule.h contestWhen()
  bool live = false;
};
constexpr int64_t CONTEST_SHOW_AHEAD_S = 30LL * 86400;   // the screen appears from 30 days before a contest
bool buildContest(const ScreenCtx &c, ContestView &v);
void drawContest(Frame &f, const ContestView &v, int page);   // a two-row name moves the countdown to page 2

// ---- milestone (tier 1) and logbook (tier 3) ----
void drawMilestone(Frame &f, const char *n, bool bright);   // the stars pulse, not the text
struct LogbookView {
  char total[16] = "", togo[24] = "", cfm[24] = "";   // cfm "" = no confirmed count: one page
  double frac = 0;                                    // total / next milestone
  uint32_t primary = COLOR_AMBER;                     // display.theme: the QSOS label
};
void logbookTogo(uint32_t n, const char *target, char *out, size_t sz);   // "158 TO 10K", "7,655 TO GO", "NEXT 100K"
void logbookCfm(uint32_t n, char *out, size_t sz);                        // "5,544 CFM", "1.2M CFM"
// Demo mode (no logbook yet): sample figures that cannot be mistaken for anyone's real log.
constexpr uint32_t DEMO_LOGBOOK_TOTAL = 1234, DEMO_LOGBOOK_CONFIRMED = 567;
bool buildLogbook(const ScreenCtx &c, LogbookView &v);
void drawLogbook(Frame &f, const LogbookView &v, int page);

// ---- today (ambient; v2.py today()): My station today, from WSJT-X (today.cpp) ----
struct TodayView {
  bool haveQsos = false, haveHeard = false;   // which pages there are (at least one when built)
  char qsos[16] = "", last[24] = "";          // "12", "LAST K9ABC" ("" = no call)
  char heard[16] = "", far[24] = "";          // "23", "FAR 6,754 MI" or "ON 20M" when no distance is known
};
constexpr uint32_t DEMO_TODAY_QSOS = 12, DEMO_TODAY_HEARD = 23, DEMO_TODAY_FAR_KM = 10877;
bool buildToday(const ScreenCtx &c, TodayView &v);
int todayPages(const TodayView &v);
void drawToday(Frame &f, const TodayView &v, int page);   // page 0 TODAY (if any QSOs), then LAST 15 MIN

// ---- custom_text (Phase 5, ambient; v2.py custom_text): Dad's own lines, still or scrolling (custom_text.cpp) ----
constexpr int CUSTOM_Y = 12;                       // one B8 row in the middle of the panel
constexpr uint32_t CUSTOM_STATIC_MS = 4000;        // a line that fits (and the least any line is up)
constexpr uint32_t CUSTOM_HOLD_MS = 1500;          // a scrolling line holds this long at its start and at its end
constexpr int SCROLL_PX_PER_STEP = 4;              // display.scrollSpeed 1-5 -> 4-20 px/s (docs/LEGIBILITY.md 8)
constexpr int SCROLL_SPEED_MAX = 5;
constexpr int CUSTOM_LINES_MAX = 5;                // schema display.customText maxItems
constexpr int CUSTOM_LINE_LEN = 160;               // 64 characters, each & becoming " AND "
// v2.py custom_clean(): upper case, & -> AND, characters B8 lacks (and '*', the degree block) left out, single spaces.
void customClean(const char *in, char *out, size_t n);
uint32_t customLineMs(const char *clean, int pxPerSecond);   // v2.py custom_line_ms()
// The cleaned, non-empty lines (demo mode with none: two sample lines). Returns the count.
int customLines(const ScreenCtx &c, char out[CUSTOM_LINES_MAX][CUSTOM_LINE_LEN]);
uint32_t customTextMs(const ScreenCtx &c);   // one pass of every line (ScreenDef::minMs)
struct CustomView {
  char line[CUSTOM_LINE_LEN] = "";
  int offset = 0;   // px into the scroll (0 = the start)
  uint32_t primary = COLOR_AMBER;
};
bool buildCustomText(const ScreenCtx &c, CustomView &v);   // the line and offset at c.msInScreen
void drawCustomText(Frame &f, const CustomView &v);

// ---- anniversary (Phase 5; v2.py anniversary): SINCE <year> on a yellow bar, <years> YEARS, LICENSED ----
void drawAnniversary(Frame &f, int years, int sinceYear, uint32_t primary, bool bright);

// ---- the hardware test card (v2.py testcard) ----
void drawTestCard(Frame &f, int page);   // page 1..3 of v2.py testcard (0 = the first-light pattern)

uint32_t auroraColor(Aurora a);   // unlikely / low gray, medium yellow, high green
void drawNotice(Frame &f, const char *l1, const char *l2 = nullptr);   // grey "not ready" text, 1 or 2 rows
