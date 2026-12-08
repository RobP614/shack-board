#include "brightness.h"

#include "config.h"

static uint8_t capped(int v) {
  if (v < 1) v = 1;
  return v > BRIGHTNESS_CAP ? BRIGHTNESS_CAP : (uint8_t)v;
}

bool inQuietHours(int m, int startMin, int endMin) {
  if (startMin < 0 || endMin < 0 || startMin == endMin) return false;
  if (startMin < endMin) return m >= startMin && m < endMin;
  return m >= startMin || m < endMin;
}

uint8_t brightnessTarget(bool haveTime, int localMinuteOfDay, uint8_t day, uint8_t night, int quietStartMin,
                         int quietEndMin) {
  const uint8_t d = capped(day);
  uint8_t n = capped(night);
  if (n > d) n = d;
  if (!haveTime) return d;
  return inQuietHours(localMinuteOfDay, quietStartMin, quietEndMin) ? n : d;
}

void BrightnessFader::jumpTo(uint8_t value) { cur_ = from_ = to_ = capped(value); }

uint8_t BrightnessFader::update(uint8_t target, uint32_t nowMs) {
  target = capped(target);
  if (target != to_) {   // new target (also mid-fade): fade from wherever we are now
    from_ = cur_;
    to_ = target;
    startMs_ = nowMs;
  }
  if (cur_ == to_) return cur_;
  const uint32_t el = nowMs - startMs_;
  if (el >= BRIGHTNESS_FADE_MS) {
    cur_ = to_;
  } else {
    const int64_t d = (int64_t)to_ - (int64_t)from_;
    cur_ = capped((int)(from_ + d * (int64_t)el / (int64_t)BRIGHTNESS_FADE_MS));
  }
  return cur_;
}
