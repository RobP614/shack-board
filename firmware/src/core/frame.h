#pragma once
// Portable (no Arduino headers) 64x32 RGB frame buffer and drawing helpers. Ported from the Bills Board
// render/frame. Mirrors tools/mockups/v2.py: Canvas.set/rect/text, tw, ctext, rtext. Colors are 0xRRGGBB.
// Text at scale 2 follows v2.py: glyphs are scaled, the letter spacing is NOT (v1 render.py scaled both).
#include <stddef.h>
#include <stdint.h>

#include "fonts_gen.h"

constexpr int FRAME_W = 64;
constexpr int FRAME_H = 32;
constexpr size_t FRAME_RGB565_BYTES = FRAME_W * FRAME_H * 2;   // GET /api/frame

struct Frame {
  uint8_t rgb[FRAME_W * FRAME_H * 3];

  void clear(uint32_t color = 0);
  // render.py Canvas.set: ignores out-of-bounds coordinates.
  void set(int x, int y, uint32_t color);
  // render.py Canvas.rect: x0..x1 and y0..y1 are INCLUSIVE.
  void rect(int x0, int y0, int x1, int y1, uint32_t color);
  uint32_t get(int x, int y) const;
};

// Text. v2.py upper-cases the input and draws a missing character as a space (font[' ']).

// v2.py tw(): sum of (glyph width * scale + spacing), minus the spacing after the last char.
int textWidth(const char *s, const Font &font = FONT_B8, int scale = 1, int spacing = 1);

// v2.py Canvas.text(): top-left at (x, y); returns the x after the last glyph's advance (width * scale + spacing).
int drawText(Frame &f, const char *s, int x, int y, uint32_t color, const Font &font = FONT_B8, int scale = 1,
             int spacing = 1);

// v2.py ctext(): x = cx - textWidth // 2.
void drawTextCentered(Frame &f, const char *s, int y, uint32_t color, const Font &font = FONT_B8, int scale = 1,
                      int cx = FRAME_W / 2, int spacing = 1);

// v2.py rtext(): the right edge of the text is xRight (inclusive).
void drawTextRight(Frame &f, const char *s, int xRight, int y, uint32_t color, const Font &font = FONT_B8,
                   int scale = 1);

// Last-resort fit (docs/LEGIBILITY.md: never overflow, never clip mid-glyph): copies `s` and drops whole
// characters (and a trailing space) from the end until it is at most maxW px wide. Returns true if it fitted
// without dropping anything. Screens try their documented abbreviations first; this only guards the rest.
bool fitText(const char *s, char *out, size_t n, int maxW, const Font &font = FONT_B8);

// 64x32 RGB565, little-endian, row-major (ARCHITECTURE section 4, GET /api/frame). `out` holds 4096 bytes.
void frameToRgb565(const Frame &f, uint8_t *out);
