#include "logbook.h"

#include <ArduinoJson.h>
#include "json_alloc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "timeutil.h"

uint32_t Logbook::nextMilestone(uint32_t total, uint32_t m) {
  if (!m) return 0;
  const uint64_t n = ((uint64_t)total / m + 1) * m;
  return n > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)n;
}

std::string Logbook::label(uint32_t n) {
  char b[24];
  if (n >= 1000000 && n % 100000 == 0) {
    if (n % 1000000 == 0) snprintf(b, sizeof b, "%uM", (unsigned)(n / 1000000));
    else snprintf(b, sizeof b, "%u.%uM", (unsigned)(n / 1000000), (unsigned)(n / 100000 % 10));
  } else if (n >= 1000 && n < 1000000 && n % 100 == 0) {
    if (n % 1000 == 0) snprintf(b, sizeof b, "%uK", (unsigned)(n / 1000));
    else snprintf(b, sizeof b, "%u.%uK", (unsigned)(n / 1000), (unsigned)(n / 100 % 10));
  } else {
    snprintf(b, sizeof b, "%u", (unsigned)n);
  }
  return b;
}

uint32_t Logbook::total(const Settings &s) const {
  const uint64_t t = (uint64_t)(s.startTotal < 0 ? 0 : s.startTotal) + (s.countWsjtx ? added_ : 0);
  return t > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)t;
}

LogbookInfo Logbook::info(const Settings &s) const {
  LogbookInfo i;
  i.total = total(s);
  i.wsjtxAdded = added_;
  i.hasConfirmed = s.showConfirmed && s.startConfirmed > 0;
  i.confirmed = i.hasConfirmed ? (uint32_t)s.startConfirmed : 0;
  const uint32_t m = s.milestone > 0 ? (uint32_t)s.milestone : 0;
  i.next = nextMilestone(i.total, m);
  if (i.next) {
    i.toGo = i.next - i.total;
    i.frac = 1.0f - (float)((double)i.toGo / (double)m);
    if (i.frac < 0) i.frac = 0;
    if (i.frac > 1) i.frac = 1;
  }
  return i;
}

static int32_t localDayKey(const Settings &s, int64_t epoch) {
  const LocalTime t = tzLocal(s.tzRule, epoch);
  return t.year * 10000 + t.month * 100 + t.day;
}

uint32_t Logbook::qsosToday(const Settings &s, int64_t now) const {
  return now > 0 && todayKey_ && localDayKey(s, now) == todayKey_ ? todayQsos_ : 0;
}

bool Logbook::onLogged(const WsjtxLoggedQso &q, const Settings &s, uint32_t nowMs, int64_t nowEpoch) {
  if (!s.wsjtxEnabled) return false;
  // No time from WSJT-X: use arrival time (still dedupes a resend; meaningless across a reboot, which is harmless).
  const long long ep = q.offEpoch ? (long long)q.offEpoch : (long long)(nowMs / 1000);
  char pre[40];
  snprintf(pre, sizeof pre, "%s|%s|", q.call, q.band);
  const size_t pl = strlen(pre);
  for (const std::string &r : recent_) {
    if (r.size() <= pl || r.compare(0, pl, pre) != 0) continue;
    const long long d = atoll(r.c_str() + pl) - ep;
    if (d <= LOGBOOK_DEDUPE_S && d >= -LOGBOOK_DEDUPE_S) return false;
  }
  char k[56];
  snprintf(k, sizeof k, "%s%lld", pre, ep);
  recent_.push_back(k);
  while ((int)recent_.size() > LOGBOOK_RECENT) recent_.erase(recent_.begin());
  dirty_ = true;
  const int64_t day = q.offEpoch ? q.offEpoch : nowEpoch;
  if (day > 0) {
    const int32_t key = localDayKey(s, day);
    if (key != todayKey_) {
      todayKey_ = key;
      todayQsos_ = 0;
    }
    if (todayQsos_ < 0xFFFFFFFFu) todayQsos_++;
    snprintf(todayCall_, sizeof todayCall_, "%s", q.call);
  }
  if (!s.countWsjtx) return false;

  const uint32_t before = total(s);
  if (added_ < 0xFFFFFFFFu) added_++;
  const uint32_t after = total(s);
  const uint32_t m = s.milestone > 0 ? (uint32_t)s.milestone : 0;
  if (m && after / m > before / m) {
    const uint32_t reached = (after / m) * m;
    if (reached > lastMilestone_) {
      lastMilestone_ = reached;
      milestoneValue = reached;
      milestoneSeq++;
    }
  }
  dirty_ = true;
  return true;
}

void Logbook::onSettingsApplied(const Settings &before, const Settings &after) {
  if (before.startTotal == after.startTotal) return;
  added_ = 0;
  // His new number is the baseline, not an event.
  const uint32_t m = after.milestone > 0 ? (uint32_t)after.milestone : 0;
  lastMilestone_ = m ? ((uint32_t)after.startTotal / m) * m : 0;
  dirty_ = true;
}

std::string Logbook::toJson() const {
  JsonDocument d(jsonAllocator());
  d["v"] = 1;
  d["wsjtxAdded"] = added_;
  d["lastMilestone"] = lastMilestone_;
  if (anniversaryYear_) d["anniversaryShown"] = anniversaryYear_;
  if (todayKey_) {
    JsonObject t = d["today"].to<JsonObject>();
    t["day"] = todayKey_;
    t["qsos"] = todayQsos_;
    t["last"] = todayCall_;
  }
  JsonArray a = d["recent"].to<JsonArray>();
  for (const std::string &r : recent_) a.add(r);
  std::string out;
  serializeJson(d, out);
  return out;
}

void Logbook::reset() {
  added_ = lastMilestone_ = 0;
  anniversaryYear_ = 0;
  todayKey_ = 0;
  todayQsos_ = 0;
  todayCall_[0] = 0;
  recent_.clear();
  dirty_ = false;
}

bool Logbook::fromJson(const char *json, size_t n) {
  reset();
  JsonDocument d(jsonAllocator());
  if (deserializeJson(d, json, n) || !d.is<JsonObject>()) return false;
  JsonVariantConst a = d["wsjtxAdded"], l = d["lastMilestone"];
  if (!a.is<uint32_t>() || (!l.isNull() && !l.is<uint32_t>())) return false;
  const uint32_t added = a.as<uint32_t>();
  if (added > 1000000000u) return false;
  added_ = added;
  lastMilestone_ = l | 0u;
  JsonVariantConst an = d["anniversaryShown"];
  if (an.is<int>() && an.as<int>() >= 1900 && an.as<int>() <= 9999) anniversaryYear_ = an.as<int>();
  JsonVariantConst td = d["today"]["day"], tq = d["today"]["qsos"];   // optional (2026-12-20); a bad one is dropped
  if (td.is<int32_t>() && td.as<int32_t>() >= 10000101 && td.as<int32_t>() <= 99991231 && tq.is<uint32_t>()) {
    todayKey_ = td.as<int32_t>();
    todayQsos_ = tq.as<uint32_t>();
    snprintf(todayCall_, sizeof todayCall_, "%s", d["today"]["last"] | "");
  }
  JsonArrayConst r = d["recent"];
  for (JsonVariantConst v : r) {
    const char *s = v | "";
    if (*s && strchr(s, '|') && (int)recent_.size() < LOGBOOK_RECENT) recent_.push_back(s);
  }
  return true;
}
