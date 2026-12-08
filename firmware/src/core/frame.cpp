#include "frame.h"

#include <stdio.h>
#include <string.h>

#include "colors.h"

void Frame::clear(uint32_t color) {
  const uint8_t r = rgbR(color), g = rgbG(color), b = rgbB(color);
  for (int i = 0; i < FRAME_W * FRAME_H; i++) {
    rgb[i * 3] = r;
    rgb[i * 3 + 1] = g;
    rgb[i * 3 + 2] = b;
  }
}

void Frame::set(int x, int y, uint32_t color) {
  if (x < 0 || y < 0 || x >= FRAME_W || y >= FRAME_H) return;
  uint8_t *p = &rgb[(y * FRAME_W + x) * 3];
  p[0] = rgbR(color);
  p[1] = rgbG(color);
  p[2] = rgbB(color);
}

uint32_t Frame::get(int x, int y) const {
  if (x < 0 || y < 0 || x >= FRAME_W || y >= FRAME_H) return 0;
  const uint8_t *p = &rgb[(y * FRAME_W + x) * 3];
  return ::rgb(p[0], p[1], p[2]);
}

void Frame::rect(int x0, int y0, int x1, int y1, uint32_t color) {
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++) set(x, y, color);
}

static char upperChar(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }

static const Glyph *findGlyph(const Font &font, char ch) {
  ch = upperChar(ch);
  size_t lo = 0, hi = font.count;
  while (lo < hi) {   // glyphs are sorted by ch
    const size_t mid = (lo + hi) / 2;
    if (font.glyphs[mid].ch == ch) return &font.glyphs[mid];
    if (font.glyphs[mid].ch < ch) lo = mid + 1;
    else hi = mid;
  }
  if (ch != ' ') return findGlyph(font, ' ');   // unknown -> space glyph (render.py font.get(ch, font[' ']))
  return nullptr;
}

int textWidth(const char *s, const Font &font, int scale, int spacing) {
  if (!s || !*s) return 0;
  int w = 0;
  for (; *s; s++) {
    const Glyph *g = findGlyph(font, *s);
    w += (g ? g->width : 1) * scale + spacing;
  }
  return w - spacing;
}

int drawText(Frame &f, const char *s, int x, int y, uint32_t color, const Font &font, int scale, int spacing) {
  if (!s) return x;
  for (; *s; s++) {
    const Glyph *g = findGlyph(font, *s);
    if (!g) continue;
    for (int gy = 0; gy < font.height; gy++) {
      const uint16_t row = g->rows[gy];
      for (int gx = 0; gx < g->width; gx++) {
        if (row & (0x8000 >> gx))
          f.rect(x + gx * scale, y + gy * scale, x + gx * scale + scale - 1, y + gy * scale + scale - 1, color);
      }
    }
    x += g->width * scale + spacing;
  }
  return x;
}

// Python's // floors; C++ / truncates. Widths are never negative, so they agree here.
void drawTextCentered(Frame &f, const char *s, int y, uint32_t color, const Font &font, int scale, int cx,
                      int spacing) {
  drawText(f, s, cx - textWidth(s, font, scale, spacing) / 2, y, color, font, scale, spacing);
}

void drawTextRight(Frame &f, const char *s, int xRight, int y, uint32_t color, const Font &font, int scale) {
  drawText(f, s, xRight - textWidth(s, font, scale) + 1, y, color, font, scale);
}

bool fitText(const char *s, char *out, size_t n, int maxW, const Font &font) {
  if (!n) return false;
  snprintf(out, n, "%s", s ? s : "");
  bool whole = strlen(out) == strlen(s ? s : "");
  size_t len = strlen(out);
  while (len > 0 && textWidth(out, font) > maxW) {
    out[--len] = 0;
    whole = false;
    while (len > 0 && out[len - 1] == ' ') out[--len] = 0;
  }
  return whole;
}

void frameToRgb565(const Frame &f, uint8_t *out) {
  for (int i = 0; i < FRAME_W * FRAME_H; i++) {
    const uint8_t *p = &f.rgb[i * 3];
    const uint16_t v = (uint16_t)(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3));
    out[i * 2] = (uint8_t)(v & 0xFF);
    out[i * 2 + 1] = (uint8_t)(v >> 8);
  }
}
