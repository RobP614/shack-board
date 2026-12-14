#pragma once
// LED-tuned colors (SPEC section 5, tools/mockups/v2.py palette). RGB888 as 0xRRGGBB.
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

// v2.py pct35(): bars, pulses and the dim half of an alert pulse (never text)
constexpr uint32_t COLOR_RED35 = rgb(82, 7, 12);
constexpr uint32_t COLOR_AMBER35 = rgb(89, 52, 0);
constexpr uint32_t COLOR_GREEN35 = rgb(0, 73, 24);
constexpr uint32_t COLOR_YELLOW35 = rgb(89, 71, 0);
constexpr uint32_t COLOR_MAGENTA35 = rgb(77, 21, 77);   // v2.py MAG35: the watch alert bar
constexpr uint32_t COLOR_TEAL35 = rgb(0, 59, 70);       // v2.py TEAL35: the NET SOON bar
constexpr uint32_t COLOR_MOON = rgb(230, 230, 200);
uint32_t dim35(uint32_t c);   // v2.py pct35(): int(v * 0.35) per channel, for the colors above
