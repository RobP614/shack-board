#pragma once
// PCF85063A RTC time registers <-> epoch, portable (hal/rtc.cpp does the I2C). Registers 0x04..0x0A:
// seconds (bit 7 = OS, oscillator stopped: time not valid), minutes, hours (24 h mode), days, weekdays, months,
// years (00..99 = 2000..2099, BCD). The chip keeps UTC here.
#include <stdint.h>

constexpr uint8_t PCF_REG_CONTROL1 = 0x00;
constexpr uint8_t PCF_REG_SECONDS = 0x04;
constexpr int PCF_TIME_REGS = 7;

// false if the OS flag is set or a field is out of range (never-set chip, flat backup battery, garbage).
bool pcfDecode(const uint8_t regs[PCF_TIME_REGS], int64_t &epoch);
// Encodes a UTC epoch (2000..2099); writing these registers also clears the OS flag.
bool pcfEncode(int64_t epoch, uint8_t regs[PCF_TIME_REGS]);
