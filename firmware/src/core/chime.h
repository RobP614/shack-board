#pragma once
// Chimes (Phase 4): short tone patterns made on the board, the sample generator that renders them, and the policy
// that decides whether one may sound. Portable and native-tested (test/test_chime); hal/audio plays the samples.
//
// Who calls what:
//   main setup():  chimeBind(&app.settings, audioPlay)     the HAL player (non-blocking enqueue; false = busy/off)
//   alert wiring:  chimeRequest(ChimeKind::Calling, nowMs)  loop task only (reads the settings without a lock)
//   setup page:    POST /api/chime-test -> Platform::chimeTest() -> plays Test, bypassing the policy
#include <stddef.h>
#include <stdint.h>

#include "settings.h"

enum class ChimeKind : uint8_t { Calling, Watch, Net, Severe, Milestone, Test };
constexpr int CHIME_KINDS = 6;

struct ChimeNote {
  uint16_t freqHz;   // 0 = rest (silence)
  uint16_t ms;
};

struct ChimePattern {
  const ChimeNote *notes;
  uint8_t count;
};

constexpr uint32_t CHIME_RATE = 48000;     // Hz, stereo int16 frames (L = R)
constexpr uint32_t CHIME_FADE_MS = 5;      // raised-cosine fade in and out on every note: no clicks
constexpr uint32_t CHIME_MAX_MS = 1200;    // every pattern is at most this long
// Peak sample at volume 100: half of full scale (-6 dBFS). With the codec DAC at 0 dB (hal/audio) this keeps the
// amp well below its maximum, so a chime never pulls the 5 V rail hard while the panel is lit. Raise only after a
// listen test with a USB meter.
constexpr int16_t CHIME_PEAK_MAX = 16384;
constexpr uint32_t CHIME_SAME_KIND_GAP_MS = 60000;   // the same kind at most once a minute
constexpr uint32_t CHIME_ANY_GAP_MS = 10000;         // any two chimes at least 10 s apart (Test is exempt)

ChimePattern chimePattern(ChimeKind k);
uint32_t chimePatternMs(ChimeKind k);       // total length, rests included
const char *chimeKindName(ChimeKind k);     // "calling", "watch", ...

// Peak amplitude for a 0-100 volume. Square-law (perceptual) curve: 30 -> 9% of CHIME_PEAK_MAX (about -21 dB),
// 0 -> 0 (silent), anything above 0 -> at least a few LSB.
int16_t chimeAmplitude(int volume);

// Streams one pattern as interleaved stereo int16 frames, in chunks of any size (the HAL feeds I2S from a task).
class ChimeSynth {
 public:
  void start(ChimeKind k, int volume);
  // Writes up to maxFrames frames (2 * maxFrames int16) into out; returns the number written, 0 when finished.
  size_t render(int16_t *out, size_t maxFrames);
  bool done() const { return pos_ >= total_; }
  uint32_t totalFrames() const { return total_; }

 private:
  ChimePattern pat_{nullptr, 0};
  int16_t amp_ = 0;
  uint8_t note_ = 0;
  uint32_t noteFrame_ = 0, noteFrames_ = 0;   // position within the current note
  uint32_t pos_ = 0, total_ = 0;
  uint32_t phase_ = 0, step_ = 0;             // 32-bit phase accumulator
  void enterNote();
};

// Master switch + the per-kind flag + the night mute (`night`: chimeNightOf). Test is always allowed (the setup
// page's button ignores the master switch and the night mute).
bool chimeAllowed(ChimeKind k, const Settings &s, bool night = false);
// True while alerts.chimeNightMute is on and the local time (station.tz) is inside the quiet hours
// (display.quietStart..quietEnd, the night-dim window). An unknown time (`haveTime` false) is never night.
bool chimeNightOf(const Settings &s, bool haveTime, int64_t epoch);

// Rate limits: the same kind once per CHIME_SAME_KIND_GAP_MS, any kind once per CHIME_ANY_GAP_MS. Test is never
// limited and never counts. check() is const; note() records a chime that was actually handed to the player.
class ChimeLimiter {
 public:
  bool check(ChimeKind k, uint32_t nowMs) const;
  void note(ChimeKind k, uint32_t nowMs);

 private:
  bool any_ = false;
  uint32_t anyMs_ = 0;
  bool kind_[CHIME_KINDS] = {};
  uint32_t kindMs_[CHIME_KINDS] = {};
};

// The player: true = accepted (queued); false = busy, audio not working, or nothing to play.
typedef bool (*ChimePlayer)(ChimeKind k, int volume);
void chimeBind(const SettingsStore *settings, ChimePlayer player);
// Applies chimeAllowed + the rate limits (and volume 0 = silent), then hands the chime to the player. A request
// the player refuses (busy) is dropped and does not count against the limits. Safe to call before chimeBind (no-op).
// `night`: chimeNightOf() for this moment. Returns true if the chime was handed to the player (for logging and tests).
bool chimeRequest(ChimeKind k, uint32_t nowMs, bool night = false);
void chimeResetForTest();   // clears the binding and the limiter (native tests)
