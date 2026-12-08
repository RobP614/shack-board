#include "rotation.h"

#include <algorithm>
#include <vector>

void Rotation::begin(uint32_t nowMs, bool playBoot) {
  booting_ = playBoot;
  showing_ = false;
  cur_ = playBoot ? &SCREEN_BOOT : nullptr;
  resumeAfter_ = nullptr;
  since_ = nowMs;
}

uint32_t Rotation::dwellMs(const ScreenDef *d, const Settings &s) const {
  const ScreenCfg *c = s.screen(d->id);
  return (uint32_t)(c ? c->dwell : d->defaultDwellS) * 1000;
}

bool Rotation::inPlaylist(const ScreenDef *d, const ScreenCtx &probe) const {
  const ScreenCfg *c = probe.s.screen(d->id);
  return c && c->enabled && d->tier == Tier::Ambient && d->available(probe);
}

// Playlist = settings.screens entries that are enabled, registered, ambient and available, by `order`.
// Empty playlist -> the clock (the board never goes blank).
const ScreenDef *Rotation::next(const ScreenCtx &probe, const ScreenDef *after) const {
  std::vector<const ScreenCfg *> cfgs;
  for (const ScreenCfg &c : probe.s.screens) cfgs.push_back(&c);
  std::stable_sort(cfgs.begin(), cfgs.end(), [](const ScreenCfg *a, const ScreenCfg *b) { return a->order < b->order; });
  std::vector<const ScreenDef *> list;
  for (const ScreenCfg *c : cfgs) {
    const ScreenDef *d = findScreen(c->id.c_str());
    if (d && inPlaylist(d, probe)) list.push_back(d);
  }
  if (list.empty()) return &SCREEN_CLOCK;
  for (size_t i = 0; i < list.size(); i++)
    if (list[i] == after) return list[(i + 1) % list.size()];
  if (after) {   // `after` left the playlist: continue with the first screen ordered after it
    const ScreenCfg *ac = probe.s.screen(after->id);
    if (ac)
      for (const ScreenDef *d : list)
        if (probe.s.screen(d->id)->order > ac->order) return d;
  }
  return list[0];
}

ScreenPick Rotation::update(uint32_t nowMs, const ScreenCtx &probe) {
  const Settings &s = probe.s;
  const uint32_t el = nowMs - since_;
  if (booting_) {
    if (el < bootDurationMs(s)) return {&SCREEN_BOOT, el};
    booting_ = false;
    cur_ = next(probe, nullptr);
    since_ = nowMs;
  } else if (showing_) {
    if (el < dwellMs(cur_, s)) return {cur_, el};
    showing_ = false;
    cur_ = next(probe, resumeAfter_);
    since_ = nowMs;
  } else if (!cur_ || !inPlaylist(cur_, probe)) {
    if (!(cur_ == &SCREEN_CLOCK && next(probe, nullptr) == &SCREEN_CLOCK)) {   // fallback clock stays put
      cur_ = next(probe, cur_);
      since_ = nowMs;
    }
  } else if (el >= dwellMs(cur_, s)) {
    cur_ = next(probe, cur_);
    since_ = nowMs;
  }
  resumeAfter_ = cur_;
  return {cur_, nowMs - since_};
}

bool Rotation::showNow(const char *id, uint32_t nowMs, const Settings &) {
  const ScreenDef *d = findScreen(id);
  if (!d) return false;
  if (!booting_ && !showing_) resumeAfter_ = cur_;
  booting_ = false;
  showing_ = true;
  cur_ = d;
  since_ = nowMs;
  return true;
}
