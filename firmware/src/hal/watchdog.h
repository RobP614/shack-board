#pragma once
// Copied from the Bills Board watchdog.h (the poll slot is for the Phase 2 feed task).
// Task watchdog (ESP-IDF TWDT, SPEC section 7). The Arduino loop task, the feed poll task (Phase 2) and the OTA task each
// subscribe and must call wdtFeed() within WDT_TIMEOUT_S, else the chip panics and resets.
//
// Long blocking network / flash calls (TLS handshake, DNS, flash erase) can legitimately take longer than the
// feed interval, so a task wraps them in WdtBlocking: it leaves the TWDT for the duration and is instead
// supervised by the loop task, which aborts (a panic reset, counted as a crash) if one call is still running after
// WDT_BLOCKING_MAX_MS. A hang inside TLS is therefore still caught, just later than a plain feed timeout.
#include <stdint.h>

enum WdtSlot : int { WDT_SLOT_POLL = 0, WDT_SLOT_OTA = 1 };

void wdtBegin();            // setup(): configure the TWDT and subscribe the calling (loop) task
void wdtSubscribeSelf();    // first thing in a task body (poll, OTA)
void wdtFeed();             // the calling task is alive
void wdtSupervise();        // loop task, every iteration: abort if a blocking call has overrun

// RAII: the calling task is inside a blocking call. Nesting is allowed (only the outermost counts).
class WdtBlocking {
 public:
  explicit WdtBlocking(int slot);
  ~WdtBlocking() { end(); }
  void end();   // leave early; the destructor then does nothing
  WdtBlocking(const WdtBlocking &) = delete;
  WdtBlocking &operator=(const WdtBlocking &) = delete;

 private:
  int slot_;
  bool active_;
};
