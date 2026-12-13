#pragma once
// Pin map for the Waveshare ESP32-S3-RGB-Matrix. HUB75 part copied unchanged from the Bills Board.
//
// Source: Waveshare's official demo
//   repo:   https://github.com/waveshareteam/ESP32-S3-RGB-Matrix
//   commit: 6e92fbe4f982d078150fa901fcc48e3f19b59313
//   file:   example/arduino_v3.3.7/01_SimpleTestShapes/platforms/esp32s3/esp32s3-default-pins.hpp
//
// The same demo configures the library as:
//   mxconfig.gpio.e   = 9;
//   mxconfig.clkphase = false;
//   mxconfig.driver   = HUB75_I2S_CFG::FM6126A;
//   dma_display->setBrightness8(90);
// (hal/display.cpp reproduces these settings.)
//
// UNVERIFIED FOR THE P3 PANEL: Bills proved this map on the P4 panel. The P3 (P3-6432-2121-16S) is said to be the
// same 1/16 scan HUB75; check row addressing, color order and the driver chip at first light (firmware/README.md).
#include <stdint.h>

constexpr int8_t PIN_HUB75_R1  = 4;
constexpr int8_t PIN_HUB75_G1  = 5;
constexpr int8_t PIN_HUB75_B1  = 6;
constexpr int8_t PIN_HUB75_R2  = 7;
constexpr int8_t PIN_HUB75_G2  = 15;
constexpr int8_t PIN_HUB75_B2  = 16;
constexpr int8_t PIN_HUB75_A   = 18;
constexpr int8_t PIN_HUB75_B   = 8;
constexpr int8_t PIN_HUB75_C   = 3;
constexpr int8_t PIN_HUB75_D   = 42;
constexpr int8_t PIN_HUB75_E   = 9;   // unused by a 1/16-scan panel; set because Waveshare's demo sets it
constexpr int8_t PIN_HUB75_LAT = 40;
constexpr int8_t PIN_HUB75_OE  = 2;
constexpr int8_t PIN_HUB75_CLK = 41;

// BOOT button: GPIO0 (ESP32-S3 strapping pin, BSP_BUTTON_MAIN_IO in Waveshare's BSP). Active low.
// Hold 5 s = erase WiFi and reboot into the setup portal.
constexpr int8_t PIN_BOOT_BUTTON = 0;

// On-board I2C bus (RTC, SHTC3, QMI8658, audio codecs). Source, same commit as above:
//   example/idf_v5.5.2/components/bsp/esp32_s3_matrix/include/bsp/config.h  (BSP_I2C_SDA 47, BSP_I2C_SCL 48)
//   example/arduino_v3.3.7/08_Sensor_Test/08_Sensor_Test.ino              (I2C_SDA_PIN 47, I2C_SCL_PIN 48)
// RTC chip: PCF85063A (example/idf_v5.5.2/components/Middleware/RTC/middle_rtc.c: pcf85063a_init(..,
// PCF85063A_ADDRESS)). 0x51 is the PCF85063A's fixed I2C address (NXP datasheet); not printed in the repo.
// Confidence: high for chip and pins (Waveshare's own BSP), verify on first boot with serial `i` (I2C scan).
constexpr int8_t PIN_I2C_SDA = 47;
constexpr int8_t PIN_I2C_SCL = 48;
constexpr uint8_t I2C_ADDR_RTC = 0x51;

// Audio: ES8311 codec (I2C 0x18 on the bus above) -> power amp -> the 8 ohm speaker header. Source, same commit:
//   example/arduino_v3.3.7/09_Music_Player/09_Music_Player.ino  (BOARD_I2S_BCLK 43, LRC 38, DOUT 21, MCLK 12,
//                                                                BOARD_PA_ENABLE 11, codec.begin(47, 48, ...))
//   example/arduino_v3.3.7/09_Music_Player/es8311.h             (ES8311_ADDR 0x18)
//   example/idf_v5.5.2/components/bsp/esp32_s3_matrix/include/bsp/config.h  (BSP_I2S_SCLK 43, MCLK 12, LCLK 38,
//                                                                DOUT 21, DSIN 39, BSP_POWER_AMP_IO 11)
// GPIO43 is UART0 TX by default; the console here is native USB (ARDUINO_USB_CDC_ON_BOOT=1), so nothing of ours uses
// UART0. The I2S input (DIN 39, the microphones) is not used. None of these are HUB75 pins.
constexpr int8_t PIN_I2S_MCLK = 12;
constexpr int8_t PIN_I2S_BCLK = 43;
constexpr int8_t PIN_I2S_WS   = 38;
constexpr int8_t PIN_I2S_DOUT = 21;
constexpr int8_t PIN_AMP_EN   = 11;   // power amp enable, active high: LOW except while a chime plays
constexpr uint8_t I2C_ADDR_ES8311 = 0x18;
