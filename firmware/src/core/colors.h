#pragma once
// LED-tuned colors (SPEC section 5, tools/mockups/ham.py). RGB888 as 0xRRGGBB.
#include <stdint.h>

constexpr uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b; }
constexpr uint8_t rgbR(uint32_t c) { return (c >> 16) & 0xFF; }
constexpr uint8_t rgbG(uint32_t c) { return (c >> 8) & 0xFF; }
constexpr uint8_t rgbB(uint32_t c) { return c & 0xFF; }

constexpr uint32_t COLOR_BLACK = rgb(0, 0, 0);
constexpr uint32_t COLOR_AMBER = rgb(255, 150, 0);
constexpr uint32_t COLOR_GREEN = rgb(0, 210, 70);
constexpr uint32_t COLOR_RED = rgb(235, 20, 35);
constexpr uint32_t COLOR_YELLOW = rgb(255, 205, 0);
constexpr uint32_t COLOR_WHITE = rgb(230, 230, 230);
constexpr uint32_t COLOR_GRAY = rgb(140, 140, 140);
constexpr uint32_t COLOR_DGRAY = rgb(40, 40, 40);
constexpr uint32_t COLOR_TEAL = rgb(0, 170, 200);
constexpr uint32_t COLOR_NAVY = rgb(10, 30, 90);
constexpr uint32_t COLOR_MAGENTA = rgb(220, 60, 220);
constexpr uint32_t COLOR_BOOT_DIM = rgb(70, 70, 70);   // ham.py boot(): calls not lit yet

// Phase 2 screens (tools/mockups/ham.py)
constexpr uint32_t COLOR_MOON = rgb(230, 230, 200);
constexpr uint32_t COLOR_NIGHT_HDR = rgb(30, 10, 60);    // night_sky header
constexpr uint32_t COLOR_GO_BAR = rgb(0, 70, 30);        // night_sky "IMAGING: GO"
constexpr uint32_t COLOR_NOGO_BAR = rgb(90, 10, 15);     // "IMAGING: NO GO"
constexpr uint32_t COLOR_RED35 = rgb(82, 7, 12);         // alert header bars at 35 %
constexpr uint32_t COLOR_AMBER35 = rgb(89, 52, 0);
