#pragma once
// Night dimming, ported from the Bills Board (model/brightness). Portable: no clock reads.
// Change from Bills: the level follows the sun at the station (display.brightDay / brightNight, never above
// BRIGHTNESS_CAP): the day level while the sun is up, fading to the night level between sunset and the end of civil
// twilight (sun 6 degrees below the horizon, when it is dark outside), and back up between the start of civil dawn and
// sunrise. Linear in the sun's altitude, so the fades take about 30 min at mid latitudes and follow the seasons; polar
// day and night need no special case. No location: night level from 18:00 to 06:00 local (the bands screen's rule).
#include <stdint.h>

// true if minute-of-day `m` is inside [start, end) (wraps midnight when start > end; start == end = never).
bool inTimeWindow(int m, int startMin, int endMin);
// Sun altitudes where the fade starts and ends (sunset / sunrise, end / start of civil twilight).
constexpr double BRIGHT_DAY_ALT = -0.833, BRIGHT_NIGHT_ALT = -6.0;
// Target for the sun's geometric altitude at the station (degrees).
uint8_t brightnessForSun(double sunAltDeg, uint8_t day, uint8_t night);
// No location: day 06:00-17:59 local, night otherwise. `haveTime` false = clock not known yet: day level.
uint8_t brightnessForClock(bool haveTime, int localMinuteOfDay, uint8_t day, uint8_t night);

// Linear fade between targets over BRIGHTNESS_FADE_MS. Call update() every loop with the current target.
class BrightnessFader {
 public:
  void begin(uint8_t value) { jumpTo(value); }
  void jumpTo(uint8_t value);
  uint8_t update(uint8_t target, uint32_t nowMs);
  uint8_t value() const { return cur_; }
  bool fading() const { return cur_ != to_; }

 private:
  uint8_t cur_ = 0, from_ = 0, to_ = 0;
  uint32_t startMs_ = 0;
};
