// Copied from the Bills Board display.cpp. Settings mirror Waveshare's demo (see include/pins.h).
//
// UNVERIFIED FOR THE P3 PANEL (check at first light, firmware/README.md):
//   - driver chip: FM6126A init is what the Waveshare demo and the Bills P4 panel use. If the P3 stays dark or shows
//     garbage, try HUB75_I2S_CFG::SHIFTREG (plain shift register) or ICN2038S.
//   - color order: the test pattern's first three bars must read RED, GREEN, BLUE.
//   - row addressing: 1/16 scan (A-D lines; E unused). Doubled or interleaved rows = wrong scan/driver.
#include "display.h"

#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

#include "config.h"
#include "pins.h"

static MatrixPanel_I2S_DMA *panel = nullptr;
static uint8_t brightness = 0;

bool displayBegin() {
  HUB75_I2S_CFG::i2s_pins pins = {PIN_HUB75_R1, PIN_HUB75_G1, PIN_HUB75_B1, PIN_HUB75_R2, PIN_HUB75_G2,
                                  PIN_HUB75_B2, PIN_HUB75_A,  PIN_HUB75_B,  PIN_HUB75_C,  PIN_HUB75_D,
                                  PIN_HUB75_E,  PIN_HUB75_LAT, PIN_HUB75_OE, PIN_HUB75_CLK};

  HUB75_I2S_CFG cfg(PANEL_W, PANEL_H, 1, pins);
  cfg.clkphase = false;
  cfg.driver = HUB75_I2S_CFG::FM6126A;
  cfg.double_buff = true;   // draw into the back buffer, flipDMABuffer() to show it

  panel = new MatrixPanel_I2S_DMA(cfg);
  if (!panel->begin()) return false;
  setBrightnessCapped(BRIGHTNESS_CAP);
  panel->clearScreen();
  panel->flipDMABuffer();
  panel->clearScreen();
  return true;
}

void setBrightnessRaw(uint8_t b) {
  brightness = b;
  if (panel) panel->setBrightness8(b);
}

void setBrightnessCapped(uint8_t b) { setBrightnessRaw(b > BRIGHTNESS_CAP ? BRIGHTNESS_CAP : b); }

uint8_t currentBrightness() { return brightness; }

void displayPresent(const Frame &f) {
  if (!panel) return;
  const uint8_t *p = f.rgb;
  for (int y = 0; y < PANEL_H; y++) {
    for (int x = 0; x < PANEL_W; x++, p += 3) {
      const int px = ROTATE_180 ? PANEL_W - 1 - x : x;
      const int py = ROTATE_180 ? PANEL_H - 1 - y : y;
      panel->drawPixelRGB888(px, py, p[0], p[1], p[2]);
    }
  }
  panel->flipDMABuffer();
}
