#include "rtc.h"

#include <Arduino.h>
#include <Wire.h>
#include <stdio.h>

#include "core/pcf85063.h"
#include "pins.h"

static bool wireStarted = false;
static void wireBegin() {
  if (wireStarted) return;
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  Wire.setTimeOut(50);   // ms: a stuck bus never blocks the loop for long
  wireStarted = true;
}
void i2cBusBegin() { wireBegin(); }

class Pcf85063 : public RtcChip {
 public:
  bool begin() override {
    wireBegin();
    Wire.beginTransmission(I2C_ADDR_RTC);
    present_ = Wire.endTransmission() == 0;
    if (present_) {   // Control_1: normal mode, 24 h, clock running (0x00); keeps the time registers
      Wire.beginTransmission(I2C_ADDR_RTC);
      Wire.write(PCF_REG_CONTROL1);
      Wire.write(0x00);
      present_ = Wire.endTransmission() == 0;
    }
    return present_;
  }
  bool present() const override { return present_; }
  bool read(int64_t &epoch) override {
    if (!present_) return false;
    Wire.beginTransmission(I2C_ADDR_RTC);
    Wire.write(PCF_REG_SECONDS);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)I2C_ADDR_RTC, PCF_TIME_REGS) != PCF_TIME_REGS) return false;
    uint8_t r[PCF_TIME_REGS];
    for (int i = 0; i < PCF_TIME_REGS; i++) r[i] = (uint8_t)Wire.read();
    return pcfDecode(r, epoch);
  }
  bool write(int64_t epoch) override {
    uint8_t r[PCF_TIME_REGS];
    if (!present_ || !pcfEncode(epoch, r)) return false;
    Wire.beginTransmission(I2C_ADDR_RTC);
    Wire.write(PCF_REG_SECONDS);
    Wire.write(r, PCF_TIME_REGS);
    return Wire.endTransmission() == 0;
  }
  const char *name() const override { return "PCF85063A"; }

 private:
  bool present_ = false;
};

RtcChip &boardRtc() {
  static Pcf85063 rtc;
  return rtc;
}

void i2cScan(char *out, int n) {
  wireBegin();
  int used = snprintf(out, n, "I2C SDA=%d SCL=%d:", PIN_I2C_SDA, PIN_I2C_SCL);
  for (uint8_t a = 1; a < 127 && used < n - 6; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) used += snprintf(out + used, n - used, " 0x%02X", a);
  }
}
