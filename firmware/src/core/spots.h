#pragma once
// POTA and DX spots on the board (Phase 4, ARCHITECTURE sections 7 and 8): the parsed relay lists, which spots are
// fresh, the watch lists, the order the screens use, and the text helpers ported from tools/mockups/v2.py
// (country_short, fit_call, spot_age, logbook / contest strings live with their screens). Portable, native-tested.
//
// DXCC watch (spots.dxWatchDxcc): the setup page stores call PREFIXES ("JA", "VP8"), not ADIF DXCC numbers. The board
// matches them itself against the spot call's DX part (dxccPart: "PJ4/K1ABC" -> PJ4), the same rule as the WSJT-X
// watchDxcc decodes, and also sends them to the relay as pfx= so a watched spot is ranked first and never cut by the
// relay's cap of 20. A relay that does not know pfx= ignores it; the board's own match still works.
#include <stddef.h>
#include <stdint.h>

struct Settings;

constexpr int SPOTS_MAX = 20;          // the relay sends at most 20
constexpr int SPOT_WATCH_RING = 32;    // spots already alerted (never alert the same spot twice)

struct Spot {
  char call[16] = "";
  char ref[12] = "";        // POTA park reference "US-1234"; DX ""
  char tag[6] = "";         // the bar's right word: POTA state "NY" (US / CA only, else ""), DX band "20M"
  char mode[8] = "";        // "CW", "SSB", "FT8", "DIGI" ... ("" = unknown)
  char country[16] = "";    // DX: countryShort() of the relay's country (fitted at parse time); POTA ""
  uint32_t freqKhz10 = 0;   // kHz x 10 (DX spots carry 0.1 kHz)
  int64_t time = 0;         // epoch s when it was spotted
  uint16_t dxcc = 0;        // ADIF entity number (DX), 0 unknown
  bool relayWatch = false;  // the relay flagged it (calls= / pfx= / dxcc=; POTA multi-park activations included)
};

struct SpotList {
  int64_t ts = 0;   // relay build time
  int n = 0;
  Spot s[SPOTS_MAX];
};

enum class SpotKind : uint8_t { Pota, Dx };

// Stable identity of a spot for "already shown" / "already alerted": call + frequency (whole kHz) + park.
uint32_t spotKey(const Spot &s);
// Spotted at most spots.maxSpotAgeMin ago (and not from the future by more than 5 min). False without a clock.
bool spotFresh(const Spot &s, int64_t now, int maxAgeMin);

// Watch lists (settings v5). POTA: a spots.potaWatch park reference, or a wsjtx.watchCalls call (compared by home
// call); `park` says which matched. DX: a wsjtx.watchCalls call (home call), or a spots.dxWatchDxcc prefix of the DX
// part. Both also
// accept the relay's flag.
bool potaWatched(const Spot &s, const Settings &st, bool *park = nullptr);
bool dxWatched(const Spot &s, const Settings &st);
bool spotWatched(SpotKind k, const Spot &s, const Settings &st);

// The fresh spots in screen order: watched first, then newest first (stable). Returns the count.
int orderedSpots(SpotKind k, const SpotList &l, const Settings &st, int64_t now, const Spot *out[SPOTS_MAX]);

// ---- text (v2.py) ----
// "14.062": kHz to MHz with 3 decimals (rounded to the kHz).
void spotFreqText(uint32_t freqKhz10, char *out, size_t n);
// v2.py spot_age(): JUST NOW, 1..59 MIN AGO, N HR AGO.
void spotAgeText(int minutes, char *out, size_t n);
// v2.py fit_call(): a DX call keeps its prefix; too wide, drop /P /M /MM /AM /QRP, then cut at a glyph.
void fitDxCall(const char *call, char *out, size_t n, int maxW = 62);
// v2.py country_short(): one row of at most maxW px (DX_SHORT table, word abbreviations, rules, glyph cut).
void countryShort(const char *name, char *out, size_t n, int maxW = 62);

// Small set of uint32 keys with FIFO replacement.
struct KeyRing {
  uint32_t k[SPOT_WATCH_RING] = {};
  int n = 0, next = 0;
  bool has(uint32_t key) const;
  void add(uint32_t key);
  void clear() { n = next = 0; }
};

// Which spot a tier-2 spot screen shows: one per turn, the first in screen order not shown yet in this round; when
// every listed spot has been shown, a new round starts (no repeats until all were shown).
struct SpotCycle {
  uint32_t turn = 0;   // ScreenPick::turn the current spot was chosen for
  bool have = false;
  Spot cur;
  uint32_t shown[SPOTS_MAX] = {};
  int nShown = 0;
  // Picks the next spot from `ordered` (orderedSpots). false = nothing to show.
  bool advance(const Spot *const *ordered, int n);
};

// A watched spot raised as a tier-1 alert (pota_watch / dx_watch): available until it has been on the panel for its
// time, or until the spot is no longer fresh (so one that waited behind ON AIR still shows if it is fresh).
struct SpotAlert {
  bool active = false, shown = false;
  uint32_t firedMs = 0, shownMs = 0;
  Spot spot;
  bool park = false;   // POTA: the park reference matched (else the call)
};
