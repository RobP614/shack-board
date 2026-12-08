#pragma once
// State of one external feed (used from Phase 2: weather, bands, ...). Every feed is optional: a failed fetch keeps
// the last good data with its age; the screen drops out of rotation when the data is missing or stale.
#include <stdint.h>

struct FeedState {
  bool ok = false;            // last fetch succeeded
  int64_t lastOkEpoch = 0;    // when the last good data arrived (0 = never)
  int lastErr = 0;            // HTTP status or negative transport error of the last failure
  uint32_t backoffS = 0;      // current retry delay
};

// Age of the last good data in seconds, -1 if never fetched or the clock is unknown.
inline int64_t feedAgeS(const FeedState &f, int64_t now) {
  return (f.lastOkEpoch > 0 && now >= f.lastOkEpoch) ? now - f.lastOkEpoch : -1;
}
// Fresh = good data no older than maxAgeS.
inline bool feedFresh(const FeedState &f, int64_t now, int64_t maxAgeS) {
  const int64_t a = feedAgeS(f, now);
  return a >= 0 && a <= maxAgeS;
}
