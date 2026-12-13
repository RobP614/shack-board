// Minimal port of Waveshare's ES8311 driver (Apache License 2.0); source and changes in es8311.h.
// Original copyright and license: https://github.com/waveshareteam/ESP32-S3-RGB-Matrix/blob/main/LICENSE
#include "es8311.h"

#include <Arduino.h>
#include <Wire.h>

#include "pins.h"

static bool writeReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(I2C_ADDR_ES8311);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool readReg(uint8_t reg, uint8_t &val) {
  Wire.beginTransmission(I2C_ADDR_ES8311);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)I2C_ADDR_ES8311, 1) != 1 || Wire.available() < 1) return false;
  val = (uint8_t)Wire.read();
  return true;
}

// Read-modify-write: keep the bits in `keep`, OR in `set` (the original's `reg &= ...; reg |= ...` steps).
static bool updateReg(uint8_t reg, uint8_t keep, uint8_t set) {
  uint8_t v;
  if (!readReg(reg, v)) return false;
  return writeReg(reg, (uint8_t)((v & keep) | set));
}

bool es8311Probe() {
  Wire.beginTransmission(I2C_ADDR_ES8311);
  return Wire.endTransmission() == 0;
}

// Waveshare's coeff_div row {12288000, 48000, pre_div 0x01, pre_multi 0x00, adc_div 0x01, dac_div 0x01,
// fs_mode 0x00, lrck_h 0x00, lrck_l 0xff, bclk_div 0x04, adc_osr 0x10, dac_osr 0x10}, applied the way their
// setSampleRate() applies it.
static const uint8_t PRE_DIV = 0x01, PRE_MULTI = 0x00, ADC_DIV = 0x01, DAC_DIV = 0x01, FS_MODE = 0x00;
static const uint8_t LRCK_H = 0x00, LRCK_L = 0xFF, BCLK_DIV = 0x04, ADC_OSR = 0x10, DAC_OSR = 0x10;

bool es8311Init() {
  if (!es8311Probe()) return false;
  bool ok = true;
  // ES8311::begin()
  ok &= writeReg(0x00, 0x1F);   // reset
  delay(20);
  ok &= writeReg(0x00, 0x00);
  ok &= writeReg(0x00, 0x80);   // power on, slave mode
  ok &= writeReg(0x01, 0x3F);   // clocks on, MCLK from the MCLK pin
  ok &= updateReg(0x06, (uint8_t)~(1u << 5), 0);   // BCLK not inverted
  // ES8311::setSampleRate(48000)
  ok &= updateReg(0x02, 0xFF, (uint8_t)(((PRE_DIV - 1) << 5) | (PRE_MULTI << 3)));
  ok &= writeReg(0x03, (uint8_t)((FS_MODE << 6) | ADC_OSR));
  ok &= writeReg(0x04, DAC_OSR);
  ok &= writeReg(0x05, (uint8_t)(((ADC_DIV - 1) << 4) | (DAC_DIV - 1)));
  ok &= updateReg(0x06, 0xE0, (uint8_t)(BCLK_DIV < 19 ? BCLK_DIV - 1 : BCLK_DIV));
  ok &= updateReg(0x07, 0xC0, LRCK_H);
  ok &= writeReg(0x08, LRCK_L);
  // ES8311::setBitsPerSample(16): SDP in / out word length 16 bit, I2S format
  ok &= updateReg(0x09, 0xFF, 3 << 2);
  ok &= updateReg(0x0A, 0xFF, 3 << 2);
  // rest of ES8311::begin()
  ok &= writeReg(0x0D, 0x01);   // analog power up
  ok &= writeReg(0x0E, 0x02);
  ok &= writeReg(0x12, 0x00);   // DAC power up
  ok &= writeReg(0x13, 0x10);   // output drive
  ok &= writeReg(0x1C, 0x6A);
  ok &= writeReg(0x37, 0x08);   // DAC EQ bypass
  // Not in Waveshare's driver: this board's ES8311 comes up with the DAC soft-muted (reg 0x31 = 0x60, DSM and DEM
  // mute). Clear both bits or nothing reaches the amp (found on the bench 2026-12-13).
  ok &= updateReg(0x31, 0x9F, 0x00);
  return ok;
}

bool es8311SetDacVolume(uint8_t reg32) { return writeReg(0x32, reg32); }

bool es8311ReadReg(uint8_t reg, uint8_t &val) { return readReg(reg, val); }
bool es8311WriteReg(uint8_t reg, uint8_t val) { return writeReg(reg, val); }
