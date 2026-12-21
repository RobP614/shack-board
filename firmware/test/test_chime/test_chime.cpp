// Native tests for core/chime: pattern lengths, the sample generator (fades, amplitude, volume 0) and the policy
// (master switch, per-kind flags, rate limits, busy player).
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include <vector>

#include "core/chime.h"

void setUp() { chimeResetForTest(); }
void tearDown() { chimeResetForTest(); }

static const ChimeKind kAll[] = {ChimeKind::Calling, ChimeKind::Watch,     ChimeKind::Net,
                                 ChimeKind::Severe,  ChimeKind::Milestone, ChimeKind::Test, ChimeKind::Space};

static std::vector<int16_t> renderAll(ChimeKind k, int volume, size_t chunk = 256) {
  ChimeSynth s;
  s.start(k, volume);
  std::vector<int16_t> out;
  std::vector<int16_t> buf(chunk * 2);
  size_t n;
  while ((n = s.render(buf.data(), chunk)) > 0) out.insert(out.end(), buf.begin(), buf.begin() + n * 2);
  TEST_ASSERT_TRUE(s.done());
  return out;
}

static void test_patterns_short_and_distinct() {
  for (ChimeKind k : kAll) {
    const ChimePattern p = chimePattern(k);
    TEST_ASSERT_NOT_NULL(p.notes);
    TEST_ASSERT_TRUE(p.count >= 2);
    const uint32_t ms = chimePatternMs(k);
    TEST_ASSERT_TRUE_MESSAGE(ms > 0 && ms <= CHIME_MAX_MS, chimeKindName(k));
    for (uint8_t i = 0; i < p.count; i++) {
      if (p.notes[i].freqHz) TEST_ASSERT_TRUE(p.notes[i].freqHz >= 400 && p.notes[i].freqHz <= 4000);
      TEST_ASSERT_TRUE(p.notes[i].ms >= 2 * CHIME_FADE_MS);   // room for both fades
    }
    // the rendered length matches the pattern
    ChimeSynth s;
    s.start(k, 50);
    TEST_ASSERT_EQUAL_UINT32(ms * (CHIME_RATE / 1000), s.totalFrames());
  }
  // the five alert kinds sound different (Test is Calling by design)
  for (int a = 0; a < 5; a++)
    for (int b = a + 1; b < 5; b++) TEST_ASSERT_TRUE(chimePattern(kAll[a]).notes != chimePattern(kAll[b]).notes);
  TEST_ASSERT_TRUE(chimePattern(ChimeKind::Test).notes == chimePattern(ChimeKind::Calling).notes);
  TEST_ASSERT_EQUAL_STRING("calling", chimeKindName(ChimeKind::Calling));
  TEST_ASSERT_EQUAL_STRING("milestone", chimeKindName(ChimeKind::Milestone));
}

static void test_render_fades_and_rests() {
  for (ChimeKind k : kAll) {
    const std::vector<int16_t> v = renderAll(k, 100, 100);   // odd chunk size: crosses note boundaries mid-chunk
    const ChimePattern p = chimePattern(k);
    TEST_ASSERT_EQUAL_UINT32(chimePatternMs(k) * (CHIME_RATE / 1000) * 2, v.size());
    size_t at = 0;
    for (uint8_t i = 0; i < p.count; i++) {
      const size_t n = (size_t)p.notes[i].ms * (CHIME_RATE / 1000);
      // every note starts and ends at exactly 0 (raised-cosine fades), both channels equal
      TEST_ASSERT_EQUAL_INT16(0, v[2 * at]);
      TEST_ASSERT_EQUAL_INT16(0, v[2 * (at + n - 1)]);
      int peak = 0;
      for (size_t j = at; j < at + n; j++) {
        TEST_ASSERT_EQUAL_INT16(v[2 * j], v[2 * j + 1]);
        peak = abs(v[2 * j]) > peak ? abs(v[2 * j]) : peak;
      }
      if (p.notes[i].freqHz == 0) TEST_ASSERT_EQUAL(0, peak);
      else TEST_ASSERT_TRUE(peak > CHIME_PEAK_MAX / 3);
      // the first sample after the fade-in start is small (no step)
      if (p.notes[i].freqHz) TEST_ASSERT_TRUE(abs(v[2 * (at + 1)]) < 50 && abs(v[2 * (at + n - 2)]) < 50);
      at += n;
    }
  }
}

static void test_amplitude_and_volume() {
  TEST_ASSERT_EQUAL_INT16(0, chimeAmplitude(0));
  TEST_ASSERT_EQUAL_INT16(0, chimeAmplitude(-5));
  TEST_ASSERT_EQUAL_INT16(CHIME_PEAK_MAX, chimeAmplitude(100));
  TEST_ASSERT_EQUAL_INT16(CHIME_PEAK_MAX, chimeAmplitude(150));
  TEST_ASSERT_TRUE(chimeAmplitude(1) > 0);
  for (int v = 1; v < 100; v++) TEST_ASSERT_TRUE(chimeAmplitude(v + 1) >= chimeAmplitude(v));
  // default 30 is gentle: about a tenth of the maximum
  TEST_ASSERT_TRUE(chimeAmplitude(30) < CHIME_PEAK_MAX / 8 && chimeAmplitude(30) > CHIME_PEAK_MAX / 20);
  // volume 0 renders all zeros (same length)
  const std::vector<int16_t> z = renderAll(ChimeKind::Milestone, 0);
  TEST_ASSERT_EQUAL_UINT32(chimePatternMs(ChimeKind::Milestone) * 48 * 2, z.size());
  for (int16_t s : z) TEST_ASSERT_EQUAL_INT16(0, s);
  // peak never exceeds the amplitude for the volume
  for (int vol : {10, 30, 100}) {
    int peak = 0;
    for (int16_t s : renderAll(ChimeKind::Severe, vol)) peak = abs(s) > peak ? abs(s) : peak;
    TEST_ASSERT_TRUE(peak <= chimeAmplitude(vol));
    TEST_ASSERT_TRUE(peak >= chimeAmplitude(vol) * 6 / 10);
  }
}

static Settings settingsFrom(const char *json) {
  SettingsStore st;
  TEST_ASSERT_TRUE(st.post(json, strlen(json)).ok);
  return st.get();
}

static void test_allowed_flags() {
  SettingsStore st;
  for (ChimeKind k : kAll)   // on by default but CALLING YOU and space weather
    TEST_ASSERT_EQUAL(k != ChimeKind::Calling && k != ChimeKind::Space, chimeAllowed(k, st.get()));
  const char *on = "{\"alerts\":{\"chimeCalling\":true,\"chimeSpace\":true}}";
  TEST_ASSERT_TRUE(st.post(on, strlen(on)).ok);
  for (ChimeKind k : kAll) TEST_ASSERT_TRUE(chimeAllowed(k, st.get()));
  const Settings off = settingsFrom("{\"alerts\":{\"chime\":false}}");
  for (ChimeKind k : kAll) TEST_ASSERT_EQUAL(k == ChimeKind::Test, chimeAllowed(k, off));
  struct { const char *key; ChimeKind k; } flags[] = {{"chimeCalling", ChimeKind::Calling},
                                                      {"chimeWatch", ChimeKind::Watch},
                                                      {"chimeNet", ChimeKind::Net},
                                                      {"chimeSevere", ChimeKind::Severe},
                                                      {"chimeMilestone", ChimeKind::Milestone},
                                                      {"chimeSpace", ChimeKind::Space}};
  for (auto &f : flags) {
    char json[120];
    snprintf(json, sizeof json, "{\"alerts\":{\"chimeCalling\":true,\"chimeSpace\":true,\"%s\":false}}", f.key);
    const Settings s = settingsFrom(json);
    for (ChimeKind k : kAll) TEST_ASSERT_EQUAL_MESSAGE(k != f.k, chimeAllowed(k, s), f.key);
  }
}

static void test_limiter() {
  ChimeLimiter l;
  const uint32_t t0 = 5000;
  TEST_ASSERT_TRUE(l.check(ChimeKind::Calling, t0));
  l.note(ChimeKind::Calling, t0);
  // any chime: 10 s
  TEST_ASSERT_FALSE(l.check(ChimeKind::Watch, t0 + 9999));
  TEST_ASSERT_TRUE(l.check(ChimeKind::Watch, t0 + 10000));
  // same kind: 60 s
  TEST_ASSERT_FALSE(l.check(ChimeKind::Calling, t0 + 59999));
  TEST_ASSERT_TRUE(l.check(ChimeKind::Calling, t0 + 60000));
  // Test is never limited and never counts
  TEST_ASSERT_TRUE(l.check(ChimeKind::Test, t0 + 1));
  l.note(ChimeKind::Test, t0 + 20000);
  TEST_ASSERT_TRUE(l.check(ChimeKind::Net, t0 + 20001));
  // millis() wrap
  ChimeLimiter w;
  w.note(ChimeKind::Net, 0xFFFFF000u);
  TEST_ASSERT_FALSE(w.check(ChimeKind::Severe, 0x00000100u));
  TEST_ASSERT_TRUE(w.check(ChimeKind::Severe, 0xFFFFF000u + 10000));
}

static std::vector<ChimeKind> played;
static std::vector<int> playedVol;
static bool playerBusy = false;
static bool fakePlayer(ChimeKind k, int volume) {
  if (playerBusy) return false;
  played.push_back(k);
  playedVol.push_back(volume);
  return true;
}

static void test_request() {
  played.clear();
  playedVol.clear();
  playerBusy = false;
  SettingsStore st;
  TEST_ASSERT_TRUE(st.post("{\"alerts\":{\"chimeCalling\":true}}", 34).ok);   // off when new
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Calling, 1000));   // unbound: no-op
  chimeBind(&st, fakePlayer);
  TEST_ASSERT_TRUE(chimeRequest(ChimeKind::Calling, 1000));
  TEST_ASSERT_EQUAL(1, (int)played.size());
  TEST_ASSERT_EQUAL(50, playedVol[0]);                          // default volume
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Watch, 5000));      // inside 10 s
  // a busy player drops the request and it does not count
  playerBusy = true;
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Watch, 12000));
  playerBusy = false;
  TEST_ASSERT_TRUE(chimeRequest(ChimeKind::Watch, 12001));
  TEST_ASSERT_EQUAL(2, (int)played.size());
  // master off: silent; flags off: silent; volume 0: silent
  const char offJson[] = "{\"alerts\":{\"chime\":false}}";
  TEST_ASSERT_TRUE(st.post(offJson, sizeof offJson - 1).ok);
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Net, 100000));
  const char onVol0[] = "{\"alerts\":{\"chime\":true,\"volume\":0}}";
  TEST_ASSERT_TRUE(st.post(onVol0, sizeof onVol0 - 1).ok);
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Net, 100000));
  const char vol70[] = "{\"alerts\":{\"volume\":70,\"chimeNet\":false}}";
  TEST_ASSERT_TRUE(st.post(vol70, sizeof vol70 - 1).ok);
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Net, 100000));
  TEST_ASSERT_TRUE(chimeRequest(ChimeKind::Severe, 100000));
  TEST_ASSERT_EQUAL(70, playedVol.back());
  TEST_ASSERT_EQUAL(3, (int)played.size());
}

// Silent hours (alerts.silentStart..silentEnd, 22:00-07:00 America/New_York by default): no chimes inside them; an
// unknown time is never silent; Test still plays. The same start and end turns them off.
static void test_night_mute() {
  SettingsStore st;
  const Settings &s = st.get();
  TEST_ASSERT_EQUAL(22 * 60, s.silentStartMin);
  TEST_ASSERT_EQUAL(7 * 60, s.silentEndMin);
  const int64_t at2159 = 1797217140, at2200 = 1797217200;   // 2026-12-14 02:59 / 03:00 UTC = 21:59 / 22:00 EST
  const int64_t at0659 = 1797249540, at0700 = 1797249600;   // 11:59 / 12:00 UTC = 06:59 / 07:00 EST
  TEST_ASSERT_FALSE(chimeNightOf(s, true, at2159));
  TEST_ASSERT_TRUE(chimeNightOf(s, true, at2200));
  TEST_ASSERT_TRUE(chimeNightOf(s, true, at0659));
  TEST_ASSERT_FALSE(chimeNightOf(s, true, at0700));
  TEST_ASSERT_FALSE(chimeNightOf(s, false, at2200));   // time not known yet
  for (ChimeKind k : kAll) TEST_ASSERT_EQUAL(k == ChimeKind::Test, chimeAllowed(k, s, true));
  // the silent hours follow the Alerts tab
  const Settings late = settingsFrom("{\"alerts\":{\"silentStart\":\"23:30\",\"silentEnd\":\"06:00\"}}");
  TEST_ASSERT_FALSE(chimeNightOf(late, true, at2200));
  TEST_ASSERT_TRUE(chimeNightOf(late, true, at2200 + 90 * 60));
  const Settings off = settingsFrom("{\"alerts\":{\"silentStart\":\"22:00\",\"silentEnd\":\"22:00\"}}");
  TEST_ASSERT_FALSE(chimeNightOf(off, true, at2200));
  TEST_ASSERT_FALSE(chimeNightOf(off, true, at0659));
  // old pages and backups: quiet hours "Show them with a chime" = silent hours off; "show" / "mute" = on
  const Settings chimeOld = settingsFrom("{\"display\":{\"quietAlerts\":\"chime\"}}");
  TEST_ASSERT_FALSE(chimeNightOf(chimeOld, true, at2200));
  const Settings mute = settingsFrom("{\"display\":{\"quietAlerts\":\"mute\"}}");
  TEST_ASSERT_TRUE(chimeNightOf(mute, true, at2200));
  TEST_ASSERT_FALSE(chimeNightOf(mute, true, at0700));
  // the v1 switch alerts.chimeNightMute (a v1 page or backup) still means the same
  TEST_ASSERT_FALSE(chimeNightOf(settingsFrom("{\"alerts\":{\"chimeNightMute\":false}}"), true, at2200));
  TEST_ASSERT_TRUE(chimeNightOf(settingsFrom("{\"alerts\":{\"chimeNightMute\":true}}"), true, at2200));
  // through chimeRequest
  played.clear();
  playerBusy = false;
  chimeBind(&st, fakePlayer);
  TEST_ASSERT_FALSE(chimeRequest(ChimeKind::Severe, 1000, chimeNightOf(s, true, at2200)));
  TEST_ASSERT_TRUE(played.empty());
  TEST_ASSERT_TRUE(chimeRequest(ChimeKind::Severe, 1000, chimeNightOf(s, true, at0700)));
  TEST_ASSERT_EQUAL(1, (int)played.size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_patterns_short_and_distinct);
  RUN_TEST(test_render_fades_and_rests);
  RUN_TEST(test_amplitude_and_volume);
  RUN_TEST(test_allowed_flags);
  RUN_TEST(test_limiter);
  RUN_TEST(test_request);
  RUN_TEST(test_night_mute);
  return UNITY_END();
}
