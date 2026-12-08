#pragma once
// Portable (no Arduino headers) 64x32 RGB frame buffer and drawing helpers. Ported from the Bills Board
// render/frame. Mirrors tools/mockups/render.py: Canvas.set/rect/text, tw, ctext, rtext. Colors are 0xRRGGBB.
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

// Text. render.py upper-cases the input and draws a missing character as a space (font[' ']).

// render.py tw(): width in px, spacing is not counted after the last char.
int textWidth(const char *s, const Font &font = FONT_F3, int scale = 1, int spacing = 1);

// render.py Canvas.text(): top-left at (x, y); returns the x after the last glyph's advance.
int drawText(Frame &f, const char *s, int x, int y, uint32_t color, const Font &font = FONT_F3, int scale = 1,
             int spacing = 1);

// render.py ctext(): x = cx - textWidth // 2.
void drawTextCentered(Frame &f, const char *s, int y, uint32_t color, const Font &font = FONT_F3, int scale = 1,
                      int cx = FRAME_W / 2);

// render.py rtext(): the right edge of the text is xRight (inclusive).
void drawTextRight(Frame &f, const char *s, int xRight, int y, uint32_t color, const Font &font = FONT_F3,
                   int scale = 1);

// 64x32 RGB565, little-endian, row-major (ARCHITECTURE section 4, GET /api/frame). `out` holds 4096 bytes.
void frameToRgb565(const Frame &f, uint8_t *out);
