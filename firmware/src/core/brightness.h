#pragma once
// Night dimming, ported from the Bills Board (model/brightness). Portable: no clock reads.
// Change from Bills: the night window is the settings' quiet hours (display.quietStart/quietEnd) in station.tz,
// and the day/night levels come from display.brightDay/brightNight. Never above BRIGHTNESS_CAP.
#include <stdint.h>

// true if minute-of-day `m` is inside [start, end) (wraps midnight when start > end; start == end = never).
bool inQuietHours(int m, int startMin, int endMin);
// Target for a local time (`haveTime` false = clock not known yet: day level).
uint8_t brightnessTarget(bool haveTime, int localMinuteOfDay, uint8_t day, uint8_t night, int quietStartMin,
                         int quietEndMin);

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
