// WSJT-X screens (SPEC sections 4-6, ARCHITECTURE section 9): tools/mockups/v2.py onair(), decodes(),
// decodes_compact(), decode_call() and logged().
//   onair        tier 1, holds for the whole QSO (2026-12-08 owner decision): while WSJT-X transmits, and between
//                transmissions while Enable TX is on and the last transmit ended under 35 s ago (WsjtxState::onAir), so
//                it drops within 35 s of Halt Tx / the QSO ending. ON AIR at 2x on a red banner, full red while
//                transmitting and 35 % red while receiving between slots; the frequency, then the mode (page 1, green)
//                or the band (page 2, teal) beside it ("14.074 FT8 20M" does not fit one row, owner decision 5).
//                Page 1's banner pulses for the first 10 s of a transmit session only, and only while transmitting
//                (rule 10). CALLING YOU and LOGGED interrupt it for their dwell (ScreenDef::preemptsHold, rotation.h).
//   decodes      tier 2, in the rotation while WSJT-X is active and there are fresh decodes to show. Callsign view
//                (3 stations: calling him / watch list / CQ), or the opt-in compact v1 view (wsjtx.compactDecodes).
//   decode_call  tier 1, 10 s when a decode addresses his call (wsjtx.h: who raises it). The bar pulses.
//   logged       tier 1, a brief steady LOGGED <call> when WSJT-X logs a QSO.
#include <stdio.h>
#include <string.h>

#include "../colors.h"
#include "views.h"

const WsjtxClient *wsjtxClientFor(const ScreenCtx &c) {
  const WsjtxState &w = c.data.wsjtx;
  if (!c.demo) return w.current(c.nowMs);
  for (const WsjtxClient &k : w.clients)
    if (k.used && k.haveStatus) return &k;
  return nullptr;
}

static uint32_t classColor(DecodeClass k) {
  switch (k) {
    case DecodeClass::Me: return COLOR_YELLOW;
    case DecodeClass::Watch: return COLOR_MAGENTA;
    case DecodeClass::Cq: return COLOR_GREEN;
    case DecodeClass::Other: break;
  }
  return COLOR_GRAY;
}

// A call that does not fit loses its prefix / suffix ("PJ4/K1ABC" -> "K1ABC"), then whole glyphs.
static void fitCall(const char *call, char *out, size_t n, int maxW, const Font &font = FONT_B8, int scale = 1) {
  if (textWidth(call, font, scale) <= maxW) {
    snprintf(out, n, "%s", call);
    return;
  }
  char base[16];
  baseCall(call, base, sizeof base);
  if (textWidth(base, font, scale) <= maxW) {
    snprintf(out, n, "%s", base);
    return;
  }
  fitText(base, out, n, maxW / scale, font);
}

// ---------------------------------------------------------------- onair
bool buildOnAir(const ScreenCtx &c, OnAirView &v) {
  const WsjtxClient *k = wsjtxClientFor(c);
  if (!k) return false;
  v.primary = themeColor(c.s.theme);
  formatMHz(k->st.dialHz, v.freq, sizeof v.freq);
  // the mode beside the frequency, at least a word space (4 px) apart inside x 4..59: MSK144 -> MSK, then cut
  const int room = (ONAIR_X1 - ONAIR_X0 + 1) - textWidth(v.freq) - 4;
  char mode[12], noDigits[12];
  snprintf(mode, sizeof mode, "%s", k->st.mode[0] ? k->st.mode : "WSJT");
  for (char *p = mode; *p; p++)
    if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 32);
  snprintf(noDigits, sizeof noDigits, "%s", mode);
  for (size_t i = strlen(noDigits); i > 1 && noDigits[i - 1] >= '0' && noDigits[i - 1] <= '9'; i--) noDigits[i - 1] = 0;
  const char *cands[] = {mode, noDigits};
  pickFit(cands, 2, v.word[0], sizeof v.word[0], room);
  snprintf(v.word[1], sizeof v.word[1], "%s", k->band);
  v.pages = k->band[0] ? 2 : 1;
  v.tx = k->haveStatus && k->st.transmitting;
  const uint32_t sessionAge = c.demo ? c.msInScreen : c.nowMs - c.data.wsjtx.txSessionMs();
  v.bright = !v.tx || pulseBright(sessionAge);
  return true;
}

void drawOnAir(Frame &f, const OnAirView &v, int page) {
  f.clear();
  const bool p2 = page % 2 == 1 && v.pages > 1;
  // receiving between transmissions: steady 35 %; transmitting: full red, page 1 pulsing early in a session
  f.rect(0, 0, 63, 19, !v.tx || (!p2 && !v.bright) ? COLOR_RED35 : COLOR_RED);
  drawTextCentered(f, "ON AIR", 2, COLOR_WHITE, FONT_B8, 2);
  drawText(f, v.freq, ONAIR_X0, 23, v.primary);   // v2.py spread(): first part at x0, last part ending at x1
  const char *word = v.word[p2 ? 1 : 0];
  drawTextRight(f, word, ONAIR_X1, 23, p2 ? COLOR_TEAL : COLOR_GREEN);
}

static bool onairAvailable(const ScreenCtx &c) {
  return c.demo || (c.s.wsjtxEnabled && c.data.wsjtx.onAir(c.nowMs));
}

static void onairRender(Frame &f, const ScreenCtx &c) {
  OnAirView v;
  if (!buildOnAir(c, v)) return drawNotice(f, "NO WSJT-X");
  drawOnAir(f, v, c.page);
}

static int onairPages(const ScreenCtx &c) {
  const WsjtxClient *k = wsjtxClientFor(c);
  return k && k->band[0] ? 2 : 1;
}

const ScreenDef SCREEN_ONAIR = {"onair", "ON AIR (WSJT-X QSO in progress)", Tier::Alert, 8, onairAvailable, onairRender,
                                "[]", onairPages, true};

// ---------------------------------------------------------------- decodes
static bool rowUsable(const ScreenCtx &c, const WsjtxDecodeRow &r, const char *band) {
  if (c.demo) return true;
  if (c.nowMs - r.ms > WSJTX_DECODE_FRESH_MS) return false;
  return !(band && band[0] && r.band[0] && strcmp(band, r.band) != 0);   // another band: before a band change
}

int decodeRows(const ScreenCtx &c, const WsjtxDecodeRow *out[3]) {
  const WsjtxState &w = c.data.wsjtx;
  const WsjtxClient *k = wsjtxClientFor(c);
  const char *band = k ? k->band : nullptr;
  // newest first, one row per station
  const WsjtxDecodeRow *cand[WSJTX_DECODES];
  int nc = 0;
  for (int i = w.decodeCount() - 1; i >= 0; i--) {
    const WsjtxDecodeRow &r = w.decode(i);
    if (r.cls == DecodeClass::Other || !r.msg.from[0] || !rowUsable(c, r, band)) continue;
    bool dup = false;
    for (int j = 0; j < nc && !dup; j++) dup = sameStation(cand[j]->msg.from, r.msg.from);
    if (!dup) cand[nc++] = &r;
  }
  // calling him first, then the watch list, then CQs; newest first within each
  const WsjtxDecodeRow *pick[3];
  int n = 0;
  for (DecodeClass want : {DecodeClass::Me, DecodeClass::Watch, DecodeClass::Cq})
    for (int j = 0; j < nc && n < 3; j++)
      if (cand[j]->cls == want) pick[n++] = cand[j];
  // shown in arrival order, newest at the bottom (ring order = arrival order)
  int m = 0;
  for (int i = 0; i < w.decodeCount() && m < n; i++)
    for (int j = 0; j < n; j++)
      if (pick[j] == &w.decode(i)) out[m++] = pick[j];
  return m;
}

bool buildDecodes(const ScreenCtx &c, DecodesView &v) {
  const WsjtxDecodeRow *rows[3];
  v.n = decodeRows(c, rows);
  for (int i = 0; i < v.n; i++) {
    DecodeLine &l = v.line[i];
    l.cls = rows[i]->cls;
    fitCall(rows[i]->msg.from, l.call, sizeof l.call, 62 - (l.cls == DecodeClass::Me ? 6 : 1) + 1);
    snprintf(l.snr, sizeof l.snr, "%+03d", (int)rows[i]->snr);
  }
  return v.n > 0;
}

void drawDecodes(Frame &f, const DecodesView &v) {
  f.clear();
  static const int rows[3] = {ROW0, ROW1, ROW2};
  for (int i = 0; i < v.n && i < 3; i++) {
    const DecodeLine &l = v.line[i];
    const int y = rows[i];
    const bool me = l.cls == DecodeClass::Me;
    const uint32_t col = classColor(l.cls);
    int x = 1;
    if (me) {   // a 35 % bar and a pointer: a shape, not only a color
      f.rect(0, y - 1, 63, y + 8, COLOR_YELLOW35);
      static const int wd[8] = {1, 2, 3, 4, 4, 3, 2, 1};
      for (int j = 0; j < 8; j++) f.rect(0, y + j, wd[j] - 1, y + j, COLOR_YELLOW);
      x = 6;
    }
    drawText(f, l.call, x, y, col);
    if (x + textWidth(l.call) + 4 + textWidth(l.snr) <= 63) drawTextRight(f, l.snr, 62, y, me ? col : COLOR_WHITE);
  }
}

int compactRows(const ScreenCtx &c, const WsjtxDecodeRow *out[4]) {
  const WsjtxState &w = c.data.wsjtx;
  const WsjtxClient *k = wsjtxClientFor(c);
  const char *band = k ? k->band : nullptr;
  const WsjtxDecodeRow *rev[4];
  int n = 0;
  for (int i = w.decodeCount() - 1; i >= 0 && n < 4; i--)
    if (rowUsable(c, w.decode(i), band)) rev[n++] = &w.decode(i);
  for (int i = 0; i < n; i++) out[i] = rev[n - 1 - i];
  return n;
}

void fitWords(const char *s, char *out, size_t n, int maxW, const Font &font) {
  snprintf(out, n, "%s", s ? s : "");
  while (textWidth(out, font) > maxW) {
    char *sp = strrchr(out, ' ');
    if (!sp || sp == out) break;
    *sp = 0;
  }
  if (textWidth(out, font) > maxW) {
    char cut[64];
    fitText(out, cut, sizeof cut, maxW, font);
    snprintf(out, n, "%s", cut);
  }
}

bool buildCompact(const ScreenCtx &c, CompactView &v) {
  v.primary = themeColor(c.s.theme);
  const WsjtxClient *k = wsjtxClientFor(c);
  if (k && k->haveStatus) {
    snprintf(v.head, sizeof v.head, "%.7s%s%s", k->st.mode[0] ? k->st.mode : "WSJT-X", k->band[0] ? " " : "", k->band);
    v.tx = k->st.transmitting;
  } else {
    snprintf(v.head, sizeof v.head, "WSJT-X");
  }
  const WsjtxDecodeRow *rows[4];
  v.n = compactRows(c, rows);
  for (int i = 0; i < v.n; i++) {
    char clean[40];   // hashed calls keep their call, without the <> S5 does not have
    size_t j = 0;
    for (const char *p = rows[i]->text; *p && j + 1 < sizeof clean; p++)
      if (*p != '<' && *p != '>') clean[j++] = *p;
    clean[j] = 0;
    fitWords(clean, v.text[i], sizeof v.text[i], FRAME_W, FONT_S5);
    v.cls[i] = rows[i]->cls;
  }
  return v.n > 0;
}

void drawCompact(Frame &f, const CompactView &v) {
  f.clear();
  f.rect(0, 0, 63, 6, COLOR_NAVY);
  drawText(f, v.head, 1, 1, v.primary, FONT_S5);
  const char *st = v.tx ? "TX" : "RX";
  drawText(f, st, 62 - textWidth(st, FONT_S5) + 1, 1, v.tx ? COLOR_RED : COLOR_GREEN, FONT_S5);
  for (int i = 0; i < v.n && i < 4; i++) drawText(f, v.text[i], 0, 8 + i * 6, classColor(v.cls[i]), FONT_S5);
}

static bool decodesAvailable(const ScreenCtx &c) {
  if (c.demo) return true;
  if (!c.s.wsjtxEnabled || !c.data.wsjtx.active(c.nowMs)) return false;
  const WsjtxDecodeRow *r[4];
  return c.s.compactDecodes ? compactRows(c, r) > 0 : decodeRows(c, r) > 0;
}

static void decodesRender(Frame &f, const ScreenCtx &c) {
  if (c.s.compactDecodes) {
    CompactView v;
    buildCompact(c, v);
    return drawCompact(f, v);
  }
  DecodesView v;
  if (!buildDecodes(c, v)) return drawNotice(f, "NO DECODES");
  drawDecodes(f, v);
}

const ScreenDef SCREEN_DECODES = {"decodes", "FT8 decodes (WSJT-X)", Tier::Live, 8, decodesAvailable, decodesRender,
                                  "[]", nullptr};

// ---------------------------------------------------------------- decode_call, logged
// v2.py decode_call() / logged(): the call at 2x (y 13), else B8 (y 17). A call too wide even for B8 shows its home
// call ("KH6/W9XYZ/P" -> W9XYZ), at 2x when that fits.
static void drawBigCall(Frame &f, const char *call, uint32_t color) {
  char base[16];
  const char *c = call;
  if (textWidth(call) > TEXT_W) {
    baseCall(call, base, sizeof base);
    c = base;
  }
  if (textWidth(c, FONT_B8, 2) <= TEXT_W) return drawTextCentered(f, c, 13, color, FONT_B8, 2);
  char fit[16];
  fitText(c, fit, sizeof fit, TEXT_W);
  drawTextCentered(f, fit, 17, color);
}

void drawDecodeCall(Frame &f, const CallView &v) {
  f.clear();
  drawBar(f, v.bright ? COLOR_YELLOW35 : dim35(COLOR_YELLOW35));
  // 63 px with a normal space: a 3 px word gap keeps it to x 1..62 (edge rule; v2.py decode_call())
  drawText(f, "CALLING", 1, ROW0, COLOR_WHITE);
  drawText(f, "YOU", 1 + textWidth("CALLING") + 3, ROW0, COLOR_WHITE);
  drawBigCall(f, v.call, COLOR_YELLOW);
}

void drawLogged(Frame &f, const char *call) {
  f.clear();
  drawBar(f, COLOR_GREEN35);
  drawTextCentered(f, "LOGGED", ROW0, COLOR_WHITE);
  drawBigCall(f, call, COLOR_GREEN);
}

static uint32_t dwellMsOf(const ScreenCtx &c, const ScreenDef &d) {
  const ScreenCfg *k = c.s.screen(d.id);
  return (uint32_t)(k ? k->dwell : d.defaultDwellS) * 1000;
}

static bool callAvailable(const ScreenCtx &c) {
  const WsjtxState &w = c.data.wsjtx;
  return c.demo || (c.s.wsjtxEnabled && w.callingSeq && c.nowMs - w.callingMs < dwellMsOf(c, SCREEN_DECODE_CALL));
}

static void callRender(Frame &f, const ScreenCtx &c) {
  CallView v;
  snprintf(v.call, sizeof v.call, "%s", c.data.wsjtx.callingCall);
  v.bright = pulseBright(c.msInScreen);
  drawDecodeCall(f, v);
}

const ScreenDef SCREEN_DECODE_CALL = {"decode_call", "Calling you (WSJT-X)", Tier::Alert, 10, callAvailable, callRender,
                                      "[]", nullptr, false, true};

static bool loggedAvailable(const ScreenCtx &c) {
  const WsjtxState &w = c.data.wsjtx;
  return c.demo || (c.s.wsjtxEnabled && w.loggedSeq && c.nowMs - w.logged.ms < dwellMsOf(c, SCREEN_LOGGED));
}

static void loggedRender(Frame &f, const ScreenCtx &c) { drawLogged(f, c.data.wsjtx.logged.call); }

const ScreenDef SCREEN_LOGGED = {"logged", "QSO logged (WSJT-X)", Tier::Alert, 6, loggedAvailable, loggedRender, "[]",
                                 nullptr, false, true};
