#include "audio.h"

#include <Arduino.h>
#include <ESP_I2S.h>

#include "es8311.h"
#include "pins.h"
#include "rtc.h"

// Codec DAC gain, fixed: 0xBF = 0 dB (0.5 dB steps). The user volume is applied to the samples (core/chime), whose
// peak at volume 100 is -6 dBFS, so the loudest chime is the DAC's full scale minus 6 dB. Waveshare's music demo ran
// this register at 0xFF (+32 dB) with the player attenuating digitally; that would clip our samples. Tune here after
// the listen test: each +12 (0x0C) is +6 dB; 0xCB is the most that keeps volume 100 out of clipping.
static const uint8_t DAC_VOLUME_REG = 0xBF;

static const uint32_t CODEC_SETTLE_MS = 40;   // silence after I2S starts, amp still off
static const uint32_t AMP_SETTLE_MS = 30;     // silence after the amp turns on, before the first tone
static const uint32_t TAIL_MS = 60;           // silence after the tones (>= DMA buffer 30 ms + ~20 ms margin)
static const size_t CHUNK_FRAMES = 240;       // one DMA frame block (5 ms at 48 kHz)

static I2SClass i2s;
static bool ok_ = false;
static const char *volatile lastError_ = "not started";
static QueueHandle_t queue_ = nullptr;
static volatile bool busy_ = false;

struct ChimeReq {
  ChimeKind kind;
  uint8_t volume;
};

void audioAmpOff() {
  pinMode(PIN_AMP_EN, OUTPUT);
  digitalWrite(PIN_AMP_EN, LOW);
}

static bool i2sStart() {
  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT, -1, PIN_I2S_MCLK);
  // STD (Philips) mode, 16-bit stereo, master; ESP_I2S sets MCLK = 256 * fs (I2S_MCLK_MULTIPLE_256 = 12.288 MHz),
  // which is the codec's coefficient row. DMA auto-clear sends zeros if the task ever falls behind.
  if (!i2s.begin(I2S_MODE_STD, CHIME_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) return false;
  i2s.setTimeout(250);   // ms per write: the DMA drains 30 ms of audio, so a stall means something is wrong
  return true;
}

static bool writeFrames(const int16_t *frames, size_t n) {
  const size_t bytes = n * 2 * sizeof(int16_t);
  return i2s.write((const uint8_t *)frames, bytes) == bytes;
}

static bool writeSilence(uint32_t ms) {
  static const int16_t zeros[CHUNK_FRAMES * 2] = {};
  uint32_t frames = ms * (CHIME_RATE / 1000);
  while (frames) {
    const size_t n = frames < CHUNK_FRAMES ? frames : CHUNK_FRAMES;
    if (!writeFrames(zeros, n)) return false;
    frames -= n;
  }
  return true;
}

static void playOne(const ChimeReq &r) {
  static int16_t buf[CHUNK_FRAMES * 2];
  static ChimeSynth synth;
  if (!i2sStart()) {
    lastError_ = "I2S would not start";
    return;
  }
  bool good = writeSilence(CODEC_SETTLE_MS);
  if (good) {
    digitalWrite(PIN_AMP_EN, HIGH);
    good = writeSilence(AMP_SETTLE_MS);
  }
  if (good) {
    synth.start(r.kind, r.volume);
    size_t n;
    while (good && (n = synth.render(buf, CHUNK_FRAMES)) > 0) good = writeFrames(buf, n);
  }
  if (good) good = writeSilence(TAIL_MS);
  digitalWrite(PIN_AMP_EN, LOW);
  i2s.end();
  if (!good) lastError_ = "I2S write timed out";
}

static void audioTask(void *) {
  for (;;) {
    ChimeReq r;
    if (xQueueReceive(queue_, &r, portMAX_DELAY) != pdTRUE) continue;
    busy_ = true;
    playOne(r);
    busy_ = false;
  }
}

bool audioBegin() {
  audioAmpOff();
  i2cBusBegin();
  // MCLK runs while the codec is set up (its power-up state machine is clocked by it); the amp stays off.
  const bool i2sUp = i2sStart();
  if (!es8311Probe()) {
    lastError_ = "ES8311 did not answer at 0x18";
  } else if (!i2sUp) {
    lastError_ = "I2S would not start";
  } else if (!es8311Init() || !es8311SetDacVolume(DAC_VOLUME_REG)) {
    lastError_ = "ES8311 init failed (I2C write)";
  } else {
    writeSilence(20);
    lastError_ = "";
    ok_ = true;
  }
  if (i2sUp) i2s.end();
  if (ok_) {
    queue_ = xQueueCreate(1, sizeof(ChimeReq));
    // Core 0 with the WiFi / fetch / OTA tasks, above their priority 1 so the DMA is always fed; it blocks in
    // i2s.write almost all the time. Not on the task watchdog: every wait inside is bounded (250 ms per write).
    if (!queue_ || xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, 3, nullptr, 0) != pdPASS) {
      lastError_ = "audio task could not start";
      ok_ = false;
    }
  }
  if (ok_) Serial.println("audio: ES8311 ok (48 kHz, amp off until a chime)");
  else Serial.printf("audio: DISABLED - %s (everything else carries on)\n", lastError_);
  return ok_;
}

bool audioOk() { return ok_; }
const char *audioLastError() { return lastError_; }
bool audioBusy() { return busy_ || (queue_ && uxQueueMessagesWaiting(queue_) > 0); }

bool audioPlay(ChimeKind k, int volume) {
  if (!ok_ || !queue_) return false;
  if (chimeAmplitude(volume) == 0) return true;   // volume 0: nothing to hear, nothing to power up
  if (audioBusy()) return false;
  const ChimeReq r{k, (uint8_t)(volume < 0 ? 0 : volume > 100 ? 100 : volume)};
  return xQueueSend(queue_, &r, 0) == pdTRUE;
}

bool audioDiag(uint8_t gainReg) {
  if (!ok_ || audioBusy()) return false;
  busy_ = true;
  Serial.print("es8311 regs:");
  for (int r = 0; r <= 0x45; r++) {
    uint8_t v = 0;
    if ((r & 15) == 0) Serial.printf("\n  %02X:", r);
    Serial.printf(es8311ReadReg((uint8_t)r, v) ? " %02X" : " --", v);
  }
  uint8_t id1 = 0, id2 = 0, ver = 0;
  es8311ReadReg(0xFD, id1); es8311ReadReg(0xFE, id2); es8311ReadReg(0xFF, ver);
  Serial.printf("\n  chip id %02X %02X ver %02X\n", id1, id2, ver);
  if (!i2sStart()) { busy_ = false; Serial.println("diag: I2S would not start"); return true; }
  bool init = es8311Init() && es8311SetDacVolume(gainReg);
  uint8_t r31 = 0;
  es8311ReadReg(0x31, r31);
  init &= es8311WriteReg(0x31, (uint8_t)(r31 & 0x9F));   // clear DSM/DEM mute bits
  uint8_t r31b = 0;
  es8311ReadReg(0x31, r31b);
  Serial.printf("diag: reg31 after init %02X, after unmute %02X\n", r31, r31b);
  Serial.printf("diag: codec re-init %s, gain reg 0x%02X, amp on, 1 kHz for 2 s\n", init ? "ok" : "FAILED", gainReg);
  writeSilence(40);
  digitalWrite(PIN_AMP_EN, HIGH);
  writeSilence(30);
  static int16_t buf[CHUNK_FRAMES * 2];
  uint32_t phase = 0, written = 0, fails = 0;
  for (int blk = 0; blk < 2 * CHIME_RATE / (int)CHUNK_FRAMES; blk++) {
    for (size_t i = 0; i < CHUNK_FRAMES; i++) {
      const int16_t v = (int16_t)(16000.0f * sinf(6.2831853f * 1000.0f * (float)phase++ / CHIME_RATE));
      buf[2 * i] = v; buf[2 * i + 1] = v;
    }
    if (writeFrames(buf, CHUNK_FRAMES)) written += CHUNK_FRAMES; else fails++;
  }
  writeSilence(60);
  Serial.printf("diag: wrote %u frames, %u failed blocks, amp pin read %d\n", (unsigned)written, (unsigned)fails,
                digitalRead(PIN_AMP_EN));
  digitalWrite(PIN_AMP_EN, LOW);
  i2s.end();
  es8311SetDacVolume(DAC_VOLUME_REG);
  busy_ = false;
  return true;
}
