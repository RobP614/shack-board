#pragma once
// Speaker: ES8311 codec over I2S0 + the board's power amp (pins in include/pins.h). Plays the chimes of core/chime
// from a small task on core 0 so the loop and the panel never wait for audio.
//
// Between chimes the amp is off (GPIO11 LOW) and I2S is stopped (no MCLK); the codec keeps its registers. Each chime:
// start I2S, 40 ms silence (codec locks to MCLK), amp on, 30 ms silence (amp settles), the tones, 60 ms silence (the
// DMA drains), amp off, stop I2S. If the codec does not answer at 0x18 audio is disabled and nothing else changes.
#include "core/chime.h"

void audioAmpOff();       // first thing in setup(): drive the amp enable LOW (no hiss or pop while booting)
bool audioBegin();        // after the I2C bus is up (timeBegin): codec init + player task; logs "audio: ..."
bool audioOk();
const char *audioLastError();   // "" = none
// Non-blocking. true = queued (or volume 0: nothing to play). false = audio off, or a chime is already playing or
// queued (the request is dropped). Any task.
bool audioPlay(ChimeKind k, int volume);
bool audioBusy();

// Bench diagnostic (serial 'A'/'B'): dumps codec registers, then plays a plain 1 kHz tone for 2 s with the amp on,
// at codec gain `gainReg`, re-initialising the codec while MCLK runs. Blocks the caller ~2.5 s. False if busy/off.
bool audioDiag(uint8_t gainReg);
