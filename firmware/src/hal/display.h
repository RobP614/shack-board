#pragma once
// HUB75 panel (double-buffered), copied from the Bills Board display.*. The app draws into a portable Frame and
// calls displayPresent() once per change; ROTATE_180 is applied there. Call only from the loop task.
#include <stdint.h>

#include "core/frame.h"

bool displayBegin();
void setBrightnessCapped(uint8_t b);   // clamps to BRIGHTNESS_CAP
void setBrightnessRaw(uint8_t b);      // bypasses the cap: calibration only
uint8_t currentBrightness();

// Copies every pixel of `f` into the back buffer, then flips: no visible tearing/flicker.
void displayPresent(const Frame &f);
