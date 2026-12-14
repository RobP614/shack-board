#include "rotation.h"

#include <algorithm>
#include <vector>

void Rotation::begin(uint32_t nowMs, bool playBoot) {
  booting_ = playBoot;
  showing_ = interrupt_ = false;
  cur_ = playBoot ? &SCREEN_BOOT : nullptr;
  resumeAfter_ = paused_ = nullptr;
  pinned_ = nullptr;
  pausedEl_ = 0;
  pending_ = 0;
  newTurn(nowMs);
}

uint32_t Rotation::dwellMs(const ScreenDef *d, const Settings &s) const {
  const ScreenCfg *c = s.screen(d->id);
  return (uint32_t)(c ? c->dwell : d->defaultDwellS) * 1000;
}

uint32_t Rotation::screenMs(const ScreenDef *d, const ScreenCtx &probe) const {
  const uint32_t t = screenMsFor(dwellMs(d, probe.s), screenPages(d, probe)), min = screenMinMs(d, probe);
  return t > min ? t : min;
}

ScreenPick Rotation::pick(const ScreenDef *d, uint32_t el, const ScreenCtx &probe) const {
  return {d, el, pageAt(el, dwellMs(d, probe.s), screenPages(d, probe)), turn_};
}

bool Rotation::inPlaylist(const ScreenDef *d, const ScreenCtx &probe) const {
  if (quiet_) {
    if (d == &SCREEN_CLOCK) return true;   // the quiet-hours clock, even when switched off in the Screens tab
    if (d->tier != Tier::Alert || probe.s.quietAlerts == QuietAlerts::Mute) return false;
  }
  const ScreenCfg *c = probe.s.screen(d->id);
  return c && c->enabled && d->available(probe);
}

uint32_t Rotation::alertMask(const ScreenCtx &probe) const {
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  uint32_t m = 0;
  for (size_t i = 0; i < n && i < 32; i++)
    if (((all[i]->tier == Tier::Alert && !all[i]->holds) || (all[i]->alertNow && all[i]->alertNow(probe))) &&
        inPlaylist(all[i], probe))
      m |= 1u << i;
  return m;
}

const ScreenDef *Rotation::holding(const ScreenCtx &probe) const {
  size_t n;
  const ScreenDef *const *all = allScreens(n);
  for (size_t i = 0; i < n; i++)
    if (all[i]->tier == Tier::Alert && all[i]->holds && inPlaylist(all[i], probe)) return all[i];
  return nullptr;
}

// Playlist = settings.screens entries that are enabled, registered and available: alert screens first (holding ones
// excluded: they only ever show as an interrupt), then live and ambient screens, each group by `order`.
// Empty playlist -> the clock (the board never goes blank). Quiet hours: the clock alone (alerts only interrupt).
const ScreenDef *Rotation::next(const ScreenCtx &probe, const ScreenDef *after) const {
  std::vector<const ScreenCfg *> cfgs;
  for (const ScreenCfg &c : probe.s.screens) cfgs.push_back(&c);
  std::stable_sort(cfgs.begin(), cfgs.end(), [](const ScreenCfg *a, const ScreenCfg *b) { return a->order < b->order; });
  std::vector<const ScreenDef *> list;
  for (int pass = 0; pass < 2; pass++)
    for (const ScreenCfg *c : cfgs) {
      const ScreenDef *d = findScreen(c->id.c_str());
      if (d && !d->holds && (d->tier == Tier::Alert) == (pass == 0) && !(quiet_ && pass == 0) && inPlaylist(d, probe))
        list.push_back(d);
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

void Rotation::startInterrupt(const ScreenDef *d, uint32_t nowMs) {
  if (!interrupt_) {   // remember the playlist screen and how far into it we were
    paused_ = cur_;
    pausedTurn_ = turn_;
    pausedEl_ = nowMs - since_;
  }
  interrupt_ = true;
  cur_ = d;
  newTurn(nowMs);
}

// Back to the playlist: the paused screen with the time it had left, or the one after it if it is done / gone.
void Rotation::resume(uint32_t nowMs, const ScreenCtx &probe) {
  interrupt_ = false;
  const ScreenDef *p = paused_;
  paused_ = nullptr;
  if (p && p->tier != Tier::Alert && inPlaylist(p, probe) && pausedEl_ < screenMs(p, probe)) {
    cur_ = p;
    since_ = nowMs - pausedEl_;
    turn_ = pausedTurn_;
    return;
  }
  if (pinned_) {   // back to the pinned screen
    cur_ = pinned_;
    if (p == pinned_) {
      since_ = nowMs - pausedEl_;
      turn_ = pausedTurn_;
    } else {
      newTurn(nowMs);
    }
    return;
  }
  const ScreenDef *was = cur_;   // the interrupt that just ended
  cur_ = next(probe, p);
  if (cur_ == was) cur_ = next(probe, cur_);   // an interrupting playlist screen (anniversary): not twice in a row
  newTurn(nowMs);
}

ScreenPick Rotation::update(uint32_t nowMs, const ScreenCtx &probe) {
  const Settings &s = probe.s;
  quiet_ = quietHoursAt(s, probe.now.valid(), probe.now.epoch);
  if (pinned_ && (nowMs - pinnedAt_ >= PIN_MS || !pinHolds(probe))) pinned_ = nullptr;
  // Alerts that just became available queue up; ones that went away leave the queue.
  const uint32_t mask = alertMask(probe);
  pending_ = (pending_ | (mask & ~alertMask_)) & mask;
  alertMask_ = mask;
  const uint32_t el = nowMs - since_;

  if (booting_) {   // the greeting is never interrupted; alerts then come first in the playlist anyway
    if (el < bootDurationMs(s)) return {&SCREEN_BOOT, el, 0, turn_};
    booting_ = false;
    pending_ = 0;
    cur_ = next(probe, nullptr);
    newTurn(nowMs);
    resumeAfter_ = cur_;
  }
  if (showing_) {
    if (el < screenMs(cur_, probe)) return pick(cur_, el, probe);
    showing_ = false;
    paused_ = nullptr;
    interrupt_ = false;
    cur_ = pinned_ ? pinned_ : next(probe, resumeAfter_);
    newTurn(nowMs);
  }

  size_t n;
  const ScreenDef *const *all = allScreens(n);
  // 1. a holding alert (ON AIR) is up for as long as it is available, except that a preempting alert (CALLING YOU,
  //    LOGGED) that becomes available meanwhile runs over it for its time; then the hold comes back. Other alerts
  //    stay queued until the hold ends.
  if (const ScreenDef *h = holding(probe)) {
    if (interrupt_ && cur_ != h && cur_->preemptsHold && inPlaylist(cur_, probe) &&
        nowMs - since_ < screenMs(cur_, probe))
      return pick(cur_, nowMs - since_, probe);
    for (size_t i = 0; i < n && i < 32; i++)
      if ((pending_ & (1u << i)) && all[i]->preemptsHold) {
        pending_ &= ~(1u << i);
        startInterrupt(all[i], nowMs);
        return pick(cur_, 0, probe);
      }
    if (cur_ != h) startInterrupt(h, nowMs);
    return pick(h, nowMs - since_, probe);
  }
  // 2. an interrupting alert runs for its time, unless it stops being available first
  if (interrupt_) {
    const bool done = cur_->holds || !inPlaylist(cur_, probe) || nowMs - since_ >= screenMs(cur_, probe);
    if (!done) return pick(cur_, nowMs - since_, probe);
  }
  // 3. the next queued alert (registry order), else back to where the playlist left off
  if (pending_) {
    for (size_t i = 0; i < n && i < 32; i++)
      if (pending_ & (1u << i)) {
        pending_ &= ~(1u << i);
        startInterrupt(all[i], nowMs);
        return pick(cur_, 0, probe);
      }
  }
  if (interrupt_) resume(nowMs, probe);

  // 4. the playlist (pinned: that screen alone, a new turn each time its dwell is over)
  if (pinned_) {
    if (cur_ != pinned_ || nowMs - since_ >= screenMs(cur_, probe)) {
      cur_ = pinned_;
      newTurn(nowMs);
    }
    resumeAfter_ = cur_;
    return pick(cur_, nowMs - since_, probe);
  }
  if (!cur_ || !inPlaylist(cur_, probe)) {
    if (!(cur_ == &SCREEN_CLOCK && next(probe, nullptr) == &SCREEN_CLOCK)) {   // fallback clock stays put
      cur_ = next(probe, cur_);
      newTurn(nowMs);
    }
  } else if (nowMs - since_ >= screenMs(cur_, probe)) {
    cur_ = next(probe, cur_);
    newTurn(nowMs);
  }
  resumeAfter_ = cur_;
  return pick(cur_, nowMs - since_, probe);
}

// A pinned screen needs something to show (its own available()); the Screens tab switch does not matter (it may be a
// "show now" of a switched-off screen). Quiet hours: only the clock.
bool Rotation::pinHolds(const ScreenCtx &probe) const {
  if (quiet_) return pinned_ == &SCREEN_CLOCK;
  return pinned_ == &SCREEN_CLOCK || pinned_->available(probe);
}

const ScreenDef *Rotation::pin(uint32_t nowMs) {
  if (booting_ || !cur_) return nullptr;
  const ScreenDef *d = interrupt_ ? paused_ : cur_;
  if (!d || d->tier == Tier::Alert) d = resumeAfter_;
  if (!d || d->tier == Tier::Alert) d = &SCREEN_CLOCK;
  pinned_ = d;
  pinnedAt_ = nowMs;
  if (showing_) {   // the shown screen stays, as the pinned one
    showing_ = false;
    resumeAfter_ = d;
  }
  return d;
}

bool Rotation::showNow(const char *id, uint32_t nowMs, const Settings &) {
  const ScreenDef *d = findScreen(id);
  if (!d) return false;
  if (!booting_ && !showing_) resumeAfter_ = interrupt_ && paused_ ? paused_ : cur_;
  booting_ = false;
  showing_ = true;
  interrupt_ = false;
  paused_ = nullptr;
  cur_ = d;
  newTurn(nowMs);
  return true;
}
