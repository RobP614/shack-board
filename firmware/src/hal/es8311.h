#pragma once
// ES8311 audio codec on the shared I2C bus (playback only: DAC -> power amp -> speaker).
//
// Minimal port of Waveshare's driver, Apache License 2.0:
//   repo:   https://github.com/waveshareteam/ESP32-S3-RGB-Matrix  (LICENSE: Apache-2.0)
//   commit: 6e92fbe4f982d078150fa901fcc48e3f19b59313
//   files:  example/arduino_v3.3.7/09_Music_Player/es8311.{h,cpp}
// Changes from the original: only the 48 kHz / MCLK 256*fs coefficient row is kept, the microphone and volume
// helpers are dropped, the bus is never begun or ended here (hal/rtc owns Wire), every register access reports
// failure, and the DAC volume register is written directly (es8311SetDacVolume).
#include <stdint.h>

// Probe + Waveshare's init sequence for 48 kHz, 16-bit, I2S slave with MCLK = 256 * 48 kHz on the MCLK pin.
// The shared bus must already be begun (i2cBusBegin). false = no ACK at 0x18 or a register write failed.
bool es8311Probe();
bool es8311Init();
// Register 0x32, DAC digital volume: 0x00 = -95.5 dB, 0.5 dB steps, 0xBF = 0 dB, 0xFF = +32 dB.
bool es8311SetDacVolume(uint8_t reg32);
bool es8311ReadReg(uint8_t reg, uint8_t &val);
bool es8311WriteReg(uint8_t reg, uint8_t val);
