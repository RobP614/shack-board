#include "fetch.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <freertos/semphr.h>
#include <time.h>

#include <atomic>

#include "config.h"
#include "memory.h"
#include "net.h"
#include "ota.h"
#include "timekeeper.h"
#include "watchdog.h"

static App *gApp = nullptr;
static SemaphoreHandle_t mu = nullptr;
static volatile bool relayGood = false;
static std::atomic<uint32_t> polls{0}, failures{0};

void dataLock() {
  if (mu) xSemaphoreTakeRecursive(mu, portMAX_DELAY);
}
void dataUnlock() {
  if (mu) xSemaphoreGiveRecursive(mu);
}
bool fetchRelayPollGood() { return relayGood; }
bool fetchRelayFailing() { return polls.load() > 0 && !relayGood; }

// One HTTPS GET of SB_RELAY_BASE + path. Returns the HTTP status (or a negative HTTPClient error) and the body.
static int relayGet(const char *path, String &body) {
  String url = String(SB_RELAY_BASE) + path;
  WdtBlocking blocking(WDT_SLOT_POLL);   // DNS + TLS + reply: supervised (75 s) instead of the 30 s feed
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  client.setTimeout(FEED_HTTP_TIMEOUT_MS / 1000);
  HTTPClient http;
  http.setConnectTimeout(FEED_HTTP_TIMEOUT_MS);
  http.setTimeout(FEED_HTTP_TIMEOUT_MS);
  http.setReuse(false);
  http.setUserAgent("ShackBoard/" FW_VERSION);
  if (!http.begin(client, url)) return -100;
  const int code = http.GET();
  if (code > 0) {
    const int size = http.getSize();
    if (size > (int)FEED_MAX_BODY) body = "";
    else body = http.getString();
    if (body.length() > FEED_MAX_BODY) body = "";
  }
  http.end();
  return code;
}

static void fetchTask(void *) {
  wdtSubscribeSelf();
  uint32_t seenConnect = netConnectCount();
  for (;;) {
    wdtFeed();
    vTaskDelay(pdMS_TO_TICKS(500));
    if (!netConnected()) continue;
    if (netConnectCount() != seenConnect) {   // WiFi came back: reset the backoff and poll everything now
      seenConnect = netConnectCount();
      DataLock lock;
      gApp->feeds.networkUp(gApp->data);
    }
    FeedRequest req;
    bool due;
    {
      DataLock lock;
      due = gApp->feeds.due(gApp->settings.get(), gApp->data, millis(), req);
    }
    if (!due) continue;
    String body;
    const int status = relayGet(req.path, body);
    wdtFeed();
    const Clock now = timeNow();
    bool good;
    {
      DataLock lock;
      good = gApp->feeds.complete(gApp->data, req, status, body.c_str(), body.length(), millis(),
                                  now.valid() ? now.epoch : 0, otaPendingVerify());
    }
    polls++;
    relayGood = good;
    if (good) {
      otaNoteGoodPoll();   // rollback gate: one good relay poll
    } else {
      failures++;
      char mem[200];
      memDescribe(mem, sizeof mem);   // TLS out of memory shows as a transport error: log the heap with every failure
      Serial.printf("fetch: %s failed (%d); %s\n", req.path, status, mem);
    }
  }
}

void fetchBegin(App *app) {
  gApp = app;
  if (!mu) mu = xSemaphoreCreateRecursiveMutex();
  xTaskCreatePinnedToCore(fetchTask, "fetch", 12288, nullptr, 1, nullptr, 0);
}

void fetchDescribe(char *out, size_t n) {
  if (!gApp) {
    snprintf(out, n, "feeds: not started");
    return;
  }
  const Clock now = timeNow();
  DataLock lock;
  const DataStore &d = gApp->data;
  int used = snprintf(out, n, "feeds (%s): polls=%u fails=%u", SB_RELAY_BASE, (unsigned)polls.load(), (unsigned)failures.load());
  for (int i = 0; i < FEED_COUNT && used > 0 && (size_t)used < n; i++) {
    const int64_t age = dataAgeS(d, (FeedId)i, now.valid() ? now.epoch : 0);
    used += snprintf(out + used, n - used, " %s=%s%s age=%llds%s%s", feedName((FeedId)i), d.feed[i].ok ? "ok" : "--",
                     d.feed[i].stale ? "(stale)" : "", (long long)age, d.feed[i].err[0] ? " " : "", d.feed[i].err);
  }
}
