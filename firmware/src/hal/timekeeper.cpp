#include "timekeeper.h"

#include <Arduino.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <time.h>

#include "config.h"
#include "rtc.h"

static volatile bool ntpSyncedFlag = false;   // set from the SNTP task
static volatile uint32_t ntpSyncs = 0;
static uint32_t rtcWrittenFor = 0;            // ntpSyncs value the RTC was last written for
static TimeSource source = TimeSource::None;
static bool ntpStarted = false;

static void onNtpSync(struct timeval *) {
  ntpSyncedFlag = true;
  ntpSyncs = ntpSyncs + 1;
}

void timeBegin() {
  sntp_set_time_sync_notification_cb(onNtpSync);
  RtcChip &rtc = boardRtc();
  if (!rtc.begin()) {
    Serial.printf("time: no %s answering on I2C (fine: waiting for NTP)\n", rtc.name());
    return;
  }
  int64_t e = 0;
  if (rtc.read(e) && rtcEpochPlausible(e)) {
    struct timeval tv = {(time_t)e, 0};
    settimeofday(&tv, nullptr);
    source = TimeSource::Rtc;
    Serial.printf("time: set from the %s RTC (epoch %lld)\n", rtc.name(), (long long)e);
  } else {
    Serial.printf("time: %s present but its time is not valid yet (waiting for NTP)\n", rtc.name());
  }
}

void timeStartNtp() {
  if (ntpStarted) return;
  configTime(0, 0, NTP_SERVER_1, NTP_SERVER_2);   // UTC; local time is computed in core/timeutil
  ntpStarted = true;
}

void timeLoop() {
  if (!ntpSyncedFlag) return;
  source = TimeSource::Ntp;
  const uint32_t n = ntpSyncs;
  if (n != rtcWrittenFor && epochPlausible(time(nullptr))) {
    rtcWrittenFor = n;
    RtcChip &rtc = boardRtc();
    if (rtc.present()) {
      const bool ok = rtc.write((int64_t)time(nullptr));
      Serial.printf("time: NTP sync %u, RTC %s\n", (unsigned)n, ok ? "updated" : "write FAILED");
    }
  }
}

Clock timeNow() {
  Clock c;
  c.epoch = (int64_t)time(nullptr);
  c.source = epochPlausible(c.epoch) ? source : TimeSource::None;
  return c;
}

void timeDescribe(char *out, int n) {
  const Clock c = timeNow();
  int64_t r = 0;
  const bool rtcOk = boardRtc().present() && boardRtc().read(r) && rtcEpochPlausible(r);
  snprintf(out, n, "time source=%s epoch=%lld ntpSyncs=%u rtc=%s%s", timeSourceName(c.source), (long long)c.epoch,
           (unsigned)ntpSyncs, boardRtc().present() ? boardRtc().name() : "absent",
           boardRtc().present() ? (rtcOk ? " (valid)" : " (not valid)") : "");
}
