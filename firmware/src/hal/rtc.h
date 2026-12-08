#pragma once
// Battery-backed RTC behind a small interface, so a different chip (or none) is a one-file change.
// The Waveshare ESP32-S3-RGB-Matrix has a PCF85063A on I2C SDA 47 / SCL 48 at 0x51 (include/pins.h, UNVERIFIED on
// the real board until first boot). A missing or silent chip is harmless: begin() returns false and the board waits
// for NTP.
#include <stdint.h>

class RtcChip {
 public:
  virtual ~RtcChip() {}
  virtual bool begin() = 0;                  // probe; false = not present
  virtual bool present() const = 0;
  virtual bool read(int64_t &epoch) = 0;     // false = absent, I2C error, or time not valid (oscillator stopped)
  virtual bool write(int64_t epoch) = 0;     // UTC
  virtual const char *name() const = 0;
};

RtcChip &boardRtc();          // the PCF85063A implementation
void i2cScan(char *out, int n);   // "0x51 0x70 ..." (serial `i`)
