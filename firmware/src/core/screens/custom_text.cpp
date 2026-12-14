// custom_text (Phase 5, tools/mockups/v2.py custom_text / custom_scroll): Dad's own lines (display.customText), one at
// a time on one B8 row (y 12) in the theme color. A line that fits 62 px is centred and still for CUSTOM_STATIC_MS. A
// wider one starts at x 1, holds CUSTOM_HOLD_MS, moves left at display.scrollSpeed x SCROLL_PX_PER_STEP px/s until its
// end is at x 62, and holds again. Glyphs are drawn whole or not at all inside x 1..62 (never cut mid-glyph, edge
// columns dark). The screen stays until every line has had one pass (ScreenDef::minMs), longer than its dwell if need
// be; a longer dwell starts the lines again. Ambient tier: in the playlist only when there is text (demo mode: two
// sample lines).
#include <stdio.h>
#include <string.h>

#include "views.h"

static bool customGlyph(char c) {
  if (c == '*') return false;   // the degree block
  for (size_t i = 0; i < FONT_B8.count; i++)
    if (FONT_B8.glyphs[i].ch == c) return true;
  return false;
}

void customClean(const char *in, char *out, size_t n) {
  size_t j = 0;
  bool space = true;   // drops leading spaces and runs of spaces
  auto put = [&](char c) {
    if (c == ' ') {
      if (space) return;
      space = true;
    } else {
      space = false;
    }
    if (j + 1 < n) out[j++] = c;
  };
  for (const char *p = in ? in : ""; *p; p++) {
    char c = *p;
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c == '&') {
      for (const char *a = " AND "; *a; a++) put(*a);
    } else if (c == ' ' || c == '\t') {
      put(' ');
    } else if (customGlyph(c)) {
      put(c);
    }
  }
  while (j > 0 && out[j - 1] == ' ') j--;
  if (n) out[j < n ? j : n - 1] = 0;
}

static int pxPerSecond(const Settings &s) {
  int v = s.scrollSpeed;
  if (v < 1) v = 1;
  if (v > SCROLL_SPEED_MAX) v = SCROLL_SPEED_MAX;
  return v * SCROLL_PX_PER_STEP;
}

uint32_t customLineMs(const char *clean, int pxPerS) {
  const int w = textWidth(clean);
  if (w <= TEXT_W) return CUSTOM_STATIC_MS;
  const uint32_t scroll = (uint32_t)(((w - TEXT_W) * 1000 + pxPerS - 1) / pxPerS);
  const uint32_t t = 2 * CUSTOM_HOLD_MS + scroll;
  return t < CUSTOM_STATIC_MS ? CUSTOM_STATIC_MS : t;
}

int customLines(const ScreenCtx &c, char out[CUSTOM_LINES_MAX][CUSTOM_LINE_LEN]) {
  int n = 0;
  for (const std::string &t : c.s.customText) {
    if (n >= CUSTOM_LINES_MAX) break;
    customClean(t.c_str(), out[n], CUSTOM_LINE_LEN);
    if (out[n][0]) n++;
  }
  if (!n && c.demo) {   // demo mode: one still line and one that scrolls
    snprintf(out[0], CUSTOM_LINE_LEN, "73 TO ALL");
    snprintf(out[1], CUSTOM_LINE_LEN, "YOUR OWN MESSAGES SCROLL ACROSS HERE");
    n = 2;
  }
  return n;
}

uint32_t customTextMs(const ScreenCtx &c) {
  char lines[CUSTOM_LINES_MAX][CUSTOM_LINE_LEN];
  const int n = customLines(c, lines);
  uint32_t t = 0;
  for (int i = 0; i < n; i++) t += customLineMs(lines[i], pxPerSecond(c.s));
  return t;
}

bool buildCustomText(const ScreenCtx &c, CustomView &v) {
  char lines[CUSTOM_LINES_MAX][CUSTOM_LINE_LEN];
  const int n = customLines(c, lines);
  if (!n) return false;
  v.primary = themeColor(c.s.theme);
  const int px = pxPerSecond(c.s);
  uint32_t total = 0;
  for (int i = 0; i < n; i++) total += customLineMs(lines[i], px);
  uint32_t t = c.msInScreen % total;
  for (int i = 0; i < n; i++) {
    const uint32_t ms = customLineMs(lines[i], px);
    if (t >= ms && i + 1 < n) {
      t -= ms;
      continue;
    }
    snprintf(v.line, sizeof v.line, "%s", lines[i]);
    const int end = textWidth(v.line) - TEXT_W;
    v.offset = 0;
    if (end > 0 && t > CUSTOM_HOLD_MS) {
      const uint32_t off = (t - CUSTOM_HOLD_MS) * (uint32_t)px / 1000;
      v.offset = off > (uint32_t)end ? end : (int)off;
    }
    return true;
  }
  return false;
}

void drawCustomText(Frame &f, const CustomView &v) {
  f.clear();
  if (textWidth(v.line) <= TEXT_W) return drawTextCentered(f, v.line, CUSTOM_Y, v.primary);
  int x = 1 - v.offset;
  char one[2] = {0, 0};
  for (const char *p = v.line; *p; p++) {
    one[0] = *p;
    const int gw = textWidth(one);
    if (x >= 1 && x + gw - 1 <= TEXT_W) drawText(f, one, x, CUSTOM_Y, v.primary);
    x += gw + 1;
  }
}

static bool customAvailable(const ScreenCtx &c) {
  char lines[CUSTOM_LINES_MAX][CUSTOM_LINE_LEN];
  return customLines(c, lines) > 0;
}

static void customRender(Frame &f, const ScreenCtx &c) {
  CustomView v;
  if (!buildCustomText(c, v)) return drawNotice(f, "NO MESSAGES");
  drawCustomText(f, v);
}

const ScreenDef SCREEN_CUSTOM_TEXT = {"custom_text", "My own messages", Tier::Ambient, 8, customAvailable, customRender,
                                      "[]", nullptr, false, false, customTextMs};
