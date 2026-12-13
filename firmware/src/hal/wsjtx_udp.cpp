#include "wsjtx_udp.h"

#include <Arduino.h>
#include <AsyncUDP.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <freertos/queue.h>
#include <stdio.h>

#include <atomic>

#include "fetch.h"
#include "net.h"

namespace {
struct Datagram {
  uint16_t len;
  uint8_t data[WSJTX_MAX_PACKET];
};
constexpr int QUEUE_LEN = 12;            // one FT8 period can bring ~30 decodes in a burst; the loop drains 16 per pass
constexpr uint32_t RETRY_MS = 10000;     // a listen that failed is retried this often
constexpr int DRAIN_PER_LOOP = 16;
}   // namespace

static AsyncUDP udp;
static QueueHandle_t queue = nullptr;
static StaticQueue_t queueState;
static std::atomic<uint32_t> received{0}, dropped{0}, oversize{0};
static bool listening = false;
static uint32_t seenConnect = 0, lastTryMs = 0;
static bool tried = false;
static bool cfgEnabled = false, cfgUnicast = false;
static std::string cfgAddr;
static int cfgPort = 0;
static char listenDesc[40] = "";

void wsjtxUdpBegin() {
  if (queue) return;
  // 12 x 1 KB: in PSRAM when there is some, so the internal heap keeps its room for TLS
  uint8_t *storage = (uint8_t *)heap_caps_malloc(QUEUE_LEN * sizeof(Datagram), MALLOC_CAP_SPIRAM);
  if (!storage) storage = (uint8_t *)malloc(QUEUE_LEN * sizeof(Datagram));
  if (!storage) {
    Serial.println("wsjtx: no memory for the UDP queue; WSJT-X is off");
    return;
  }
  queue = xQueueCreateStatic(QUEUE_LEN, sizeof(Datagram), storage, &queueState);
  udp.onPacket([](AsyncUDPPacket &p) {   // async_udp task: copy only
    static Datagram d;                   // one callback at a time (a single task); keeps 1 KB off its stack
    const size_t n = p.length();
    if (n > WSJTX_MAX_PACKET) {
      oversize++;
      return;
    }
    d.len = (uint16_t)n;
    memcpy(d.data, p.data(), n);
    if (xQueueSend(queue, &d, 0) == pdTRUE) received++;
    else dropped++;
  });
}

static void stopListening() {
  if (listening) udp.close();
  listening = false;
  listenDesc[0] = 0;
}

static bool startListening(const Settings &s) {
  bool ok;
  if (s.wsjtxUnicast) {
    ok = udp.listen((uint16_t)s.wsjtxPort);
    snprintf(listenDesc, sizeof listenDesc, "unicast %s:%d", WiFi.localIP().toString().c_str(), s.wsjtxPort);
  } else {
    IPAddress group;
    ok = group.fromString(s.wsjtxAddr.c_str());
    // 224.0.0.1 is the all-hosts group: every host is always a member and lwIP refuses to join it (igmp_joingroup
    // returns ERR_VAL, found on first light). Packets to it reach a socket bound to any address, so just listen.
    if (ok && group == IPAddress(224, 0, 0, 1)) ok = udp.listen((uint16_t)s.wsjtxPort);
    else if (ok) ok = udp.listenMulticast(group, (uint16_t)s.wsjtxPort, 1, TCPIP_ADAPTER_IF_STA);
    snprintf(listenDesc, sizeof listenDesc, "%s:%d", s.wsjtxAddr.c_str(), s.wsjtxPort);
  }
  if (!ok) listenDesc[0] = 0;
  return ok;
}

void wsjtxUdpLoop(App &app) {
  if (!queue) return;
  const uint32_t now = millis();
  {
    const Settings &s = app.settings.get();   // settings change on this task only (web server)
    const bool want = s.wsjtxEnabled && netConnected();
    const bool changed = s.wsjtxEnabled != cfgEnabled || s.wsjtxUnicast != cfgUnicast || s.wsjtxAddr != cfgAddr ||
                         s.wsjtxPort != cfgPort;
    const bool reconnected = netConnectCount() != seenConnect;
    if (changed || reconnected || !want) {
      if (listening && (changed || reconnected || !want)) {
        stopListening();
        Serial.println(want ? "wsjtx: restarting the UDP listener" : "wsjtx: UDP listener stopped");
      }
      cfgEnabled = s.wsjtxEnabled;
      cfgUnicast = s.wsjtxUnicast;
      cfgAddr = s.wsjtxAddr;
      cfgPort = s.wsjtxPort;
      seenConnect = netConnectCount();
      tried = false;
    }
    if (want && !listening && (!tried || now - lastTryMs >= RETRY_MS)) {
      tried = true;
      lastTryMs = now;
      listening = startListening(s);
      if (listening) Serial.printf("wsjtx: listening on %s\n", listenDesc);
      else Serial.printf("wsjtx: could not listen (%s %s:%d), retrying in 10 s\n", s.wsjtxUnicast ? "unicast" : "multicast",
                         s.wsjtxAddr.c_str(), s.wsjtxPort);
    }
  }
  static Datagram d;
  for (int i = 0; i < DRAIN_PER_LOOP && xQueueReceive(queue, &d, 0) == pdTRUE; i++) {
    DataLock lock;
    app.wsjtxPacket(d.data, d.len, millis());
  }
}

std::string wsjtxUdpListen() { return listenDesc; }

void wsjtxUdpDescribe(char *out, size_t n) {
  snprintf(out, n, "wsjtx: %s received=%u dropped=%u oversize=%u", listening ? listenDesc : "not listening",
           (unsigned)received.load(), (unsigned)dropped.load(), (unsigned)oversize.load());
}
