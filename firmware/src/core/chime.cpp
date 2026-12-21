#include "chime.h"

#include <math.h>

#include "brightness.h"
#include "timeutil.h"

// ---------------------------------------------------------------- patterns
// Kept between 500 Hz and 2.1 kHz: the small 8 ohm speaker on the controller reproduces little below ~400 Hz.
// Notes: E5 659, A5 880, B5 988, G5 784, C6 1047, D6 1175, E6 1319, G6 1568, C7 2093.
static const ChimeNote kCalling[] = {{784, 180}, {0, 40}, {1047, 320}};                       // two rising notes
static const ChimeNote kWatch[] = {{1047, 110}, {0, 30}, {1319, 110}, {0, 30}, {1568, 200}};  // three quick notes
static const ChimeNote kNet[] = {{880, 260}, {0, 60}, {659, 380}};                            // soft falling two-tone
static const ChimeNote kSevere[] = {{659, 90}, {988, 90}, {0, 40}, {659, 90},                 // three low-high pairs
                                    {988, 90}, {0, 40}, {659, 90}, {988, 90}};
static const ChimeNote kMilestone[] = {{1047, 120}, {0, 20}, {1319, 120}, {0, 20},           // little fanfare
                                       {1568, 120}, {0, 20}, {2093, 420}};

static const ChimeNote kSpace[] = {{1568, 160}, {0, 40}, {1175, 160}, {0, 40}, {880, 300}};    // three falling notes

#define PAT(a) ChimePattern{a, (uint8_t)(sizeof(a) / sizeof(a[0]))}

ChimePattern chimePattern(ChimeKind k) {
  switch (k) {
    case ChimeKind::Calling: return PAT(kCalling);
    case ChimeKind::Watch: return PAT(kWatch);
    case ChimeKind::Net: return PAT(kNet);
    case ChimeKind::Severe: return PAT(kSevere);
    case ChimeKind::Milestone: return PAT(kMilestone);
    case ChimeKind::Test: return PAT(kCalling);
    case ChimeKind::Space: return PAT(kSpace);
  }
  return ChimePattern{nullptr, 0};
}

uint32_t chimePatternMs(ChimeKind k) {
  const ChimePattern p = chimePattern(k);
  uint32_t ms = 0;
  for (uint8_t i = 0; i < p.count; i++) ms += p.notes[i].ms;
  return ms;
}

const char *chimeKindName(ChimeKind k) {
  switch (k) {
    case ChimeKind::Calling: return "calling";
    case ChimeKind::Watch: return "watch";
    case ChimeKind::Net: return "net";
    case ChimeKind::Severe: return "severe";
    case ChimeKind::Milestone: return "milestone";
    case ChimeKind::Test: return "test";
    case ChimeKind::Space: return "space";
  }
  return "?";
}

int16_t chimeAmplitude(int volume) {
  if (volume <= 0) return 0;
  if (volume > 100) volume = 100;
  int32_t a = (int32_t)CHIME_PEAK_MAX * volume * volume / 10000;
  if (a < 4) a = 4;
  return (int16_t)a;
}

// ---------------------------------------------------------------- synth
static const int SINE_BITS = 10;
static const int SINE_N = 1 << SINE_BITS;
static float sineTable[SINE_N + 1];
static bool sineReady = false;

static void sineInit() {
  if (sineReady) return;
  for (int i = 0; i <= SINE_N; i++) sineTable[i] = sinf(2.0f * (float)M_PI * (float)i / (float)SINE_N);
  sineReady = true;
}

static inline float sineAt(uint32_t phase) {   // linear interpolation in a 1024-entry table
  const uint32_t idx = phase >> (32 - SINE_BITS);
  const float frac = (float)(phase & ((1u << (32 - SINE_BITS)) - 1)) * (1.0f / (float)(1u << (32 - SINE_BITS)));
  return sineTable[idx] + (sineTable[idx + 1] - sineTable[idx]) * frac;
}

static uint32_t framesOf(uint16_t ms) { return (uint32_t)ms * (CHIME_RATE / 1000); }

void ChimeSynth::start(ChimeKind k, int volume) {
  sineInit();
  pat_ = chimePattern(k);
  amp_ = chimeAmplitude(volume);
  total_ = 0;
  for (uint8_t i = 0; i < pat_.count; i++) total_ += framesOf(pat_.notes[i].ms);
  pos_ = 0;
  note_ = 0;
  enterNote();
}

void ChimeSynth::enterNote() {
  noteFrame_ = 0;
  phase_ = 0;
  if (note_ >= pat_.count) {
    noteFrames_ = 0;
    step_ = 0;
    return;
  }
  noteFrames_ = framesOf(pat_.notes[note_].ms);
  step_ = (uint32_t)(((uint64_t)pat_.notes[note_].freqHz << 32) / CHIME_RATE);
}

size_t ChimeSynth::render(int16_t *out, size_t maxFrames) {
  size_t n = 0;
  static const uint32_t FADE = CHIME_FADE_MS * (CHIME_RATE / 1000);
  while (n < maxFrames && pos_ < total_) {
    while (noteFrame_ >= noteFrames_ && note_ < pat_.count) {
      note_++;
      enterNote();
    }
    if (note_ >= pat_.count) break;
    const ChimeNote &nt = pat_.notes[note_];
    int16_t v = 0;
    if (nt.freqHz && amp_) {
      const uint32_t len = noteFrames_, i = noteFrame_, back = len - 1 - i;
      const uint32_t fade = len >= 2 * FADE ? FADE : len / 2;
      float env = 1.0f;
      if (fade) {
        if (i < fade) env *= 0.5f * (1.0f - cosf((float)M_PI * (float)i / (float)fade));
        if (back < fade) env *= 0.5f * (1.0f - cosf((float)M_PI * (float)back / (float)fade));
      }
      env *= 1.0f - 0.35f * (float)i / (float)len;   // a gentle decay: bell-like rather than a flat beep
      // Fundamental plus a soft octave overtone, normalised so the peak never exceeds amp_.
      const float s = (sineAt(phase_) + 0.25f * sineAt(phase_ * 2u)) * (1.0f / 1.25f);
      const float x = s * env * (float)amp_;
      v = (int16_t)lrintf(x);
      phase_ += step_;
    }
    out[2 * n] = v;
    out[2 * n + 1] = v;
    n++;
    noteFrame_++;
    pos_++;
  }
  return n;
}

// ---------------------------------------------------------------- policy
bool chimeNightOf(const Settings &s, bool haveTime, int64_t epoch) { return silentHoursAt(s, haveTime, epoch); }

bool chimeAllowed(ChimeKind k, const Settings &s, bool night) {
  if (k == ChimeKind::Test) return true;
  if (!s.chime || night) return false;
  switch (k) {
    case ChimeKind::Calling: return s.chimeCalling;
    case ChimeKind::Watch: return s.chimeWatch;
    case ChimeKind::Net: return s.chimeNet;
    case ChimeKind::Severe: return s.chimeSevere;
    case ChimeKind::Milestone: return s.chimeMilestone;
    case ChimeKind::Space: return s.chimeSpace;
    case ChimeKind::Test: return true;
  }
  return false;
}

bool ChimeLimiter::check(ChimeKind k, uint32_t nowMs) const {
  if (k == ChimeKind::Test) return true;
  const int i = (int)k;
  if (any_ && (uint32_t)(nowMs - anyMs_) < CHIME_ANY_GAP_MS) return false;
  if (kind_[i] && (uint32_t)(nowMs - kindMs_[i]) < CHIME_SAME_KIND_GAP_MS) return false;
  return true;
}

void ChimeLimiter::note(ChimeKind k, uint32_t nowMs) {
  if (k == ChimeKind::Test) return;
  any_ = true;
  anyMs_ = nowMs;
  kind_[(int)k] = true;
  kindMs_[(int)k] = nowMs;
}

static const SettingsStore *boundSettings = nullptr;
static ChimePlayer boundPlayer = nullptr;
static ChimeLimiter limiter;

void chimeBind(const SettingsStore *settings, ChimePlayer player) {
  boundSettings = settings;
  boundPlayer = player;
}

bool chimeRequest(ChimeKind k, uint32_t nowMs, bool night) {
  if (!boundSettings || !boundPlayer) return false;
  const Settings &s = boundSettings->get();
  if (!chimeAllowed(k, s, night) || chimeAmplitude(s.volume) == 0) return false;
  if (!limiter.check(k, nowMs)) return false;
  if (!boundPlayer(k, s.volume)) return false;
  limiter.note(k, nowMs);
  return true;
}

void chimeResetForTest() {
  boundSettings = nullptr;
  boundPlayer = nullptr;
  limiter = ChimeLimiter();
}
