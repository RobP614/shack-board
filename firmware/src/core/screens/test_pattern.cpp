// Test pattern for first light on the P3 panel (POST /api/test-pattern, serial `t`).
//   row 0     : corner markers, top-left GREEN, top-right BLUE (orientation: text must read upright)
//   y 1..5    : "1PX" (left half) and "2PX" (right half) labels
//   y 8..15   : the same shapes drawn with 1-px strokes (left) and 2-px strokes (right): box, dot, diagonal, bar
//   y 17, 23  : F3 "2ND AND 7" vs "2ND & 7" (amber) to judge the '&' glyph; "W2MXL" (white) and "4:34P" (gray, the
//               clock's smallest text) on the right
//   y 29..31  : color bars, left to right: pure RED, GREEN, BLUE (color order check), WHITE, AMBER, YELLOW, TEAL,
//               NAVY (the header color)
#include "../colors.h"
#include "registry.h"

static bool testAvailable(const ScreenCtx &) { return true; }

static void box(Frame &f, int x0, int y0, int x1, int y1, int t, uint32_t c) {
  f.rect(x0, y0, x1, y0 + t - 1, c);
  f.rect(x0, y1 - t + 1, x1, y1, c);
  f.rect(x0, y0, x0 + t - 1, y1, c);
  f.rect(x1 - t + 1, y0, x1, y1, c);
}

static void testRender(Frame &f, const ScreenCtx &) {
  f.clear();
  f.set(0, 0, rgb(0, 255, 0));
  f.set(63, 0, rgb(0, 0, 255));
  drawText(f, "1PX", 2, 1, COLOR_WHITE);
  drawText(f, "2PX", 34, 1, COLOR_WHITE);
  // 1-px strokes
  box(f, 1, 8, 12, 15, 1, COLOR_WHITE);
  f.set(6, 11, COLOR_WHITE);
  for (int i = 0; i < 8; i++) f.set(15 + i, 8 + i, COLOR_WHITE);
  f.rect(26, 8, 26, 15, COLOR_WHITE);
  f.rect(28, 8, 30, 8, COLOR_WHITE);
  // 2-px strokes
  box(f, 33, 8, 46, 15, 2, COLOR_WHITE);
  f.rect(39, 11, 40, 12, COLOR_WHITE);
  for (int i = 0; i < 8; i++) f.rect(48 + i, 8 + i, 49 + i, 8 + i, COLOR_WHITE);
  f.rect(59, 8, 60, 15, COLOR_WHITE);
  f.rect(62, 8, 63, 9, COLOR_WHITE);
  // text legibility
  drawText(f, "2ND AND 7", 1, 17, COLOR_AMBER);
  drawText(f, "2ND & 7", 1, 23, COLOR_AMBER);
  drawTextRight(f, "W2MXL", 62, 17, COLOR_WHITE);
  drawTextRight(f, "4:34P", 62, 23, COLOR_GRAY);
  // color bars
  static const uint32_t bars[8] = {rgb(255, 0, 0), rgb(0, 255, 0), rgb(0, 0, 255), COLOR_WHITE,
                                   COLOR_AMBER,    COLOR_YELLOW,   COLOR_TEAL,     COLOR_NAVY};
  for (int i = 0; i < 8; i++) f.rect(i * 8, 29, i * 8 + 7, 31, bars[i]);
}

const ScreenDef SCREEN_TEST = {"test", "Test pattern", Tier::Ambient, 8, testAvailable, testRender, "[]"};
