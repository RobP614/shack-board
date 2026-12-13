// Adapted from the Bills Board net.cpp (same portal flow and recovery rules; NTP moved to timekeeper.cpp).
#include "net.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_wifi.h>

#include "config.h"
#include "core/wifi_recovery.h"
#include "pins.h"

static WiFiManager wm;
static bool portalOpen = false;
static char host[33] = "w2mxl-board";
static volatile uint32_t connectCount = 0;
static uint32_t connectedSince = 0;   // millis() when the current connection started, 0 = not connected
static uint32_t portalSuccessAt = 0;  // millis() when the portal flow got a connection, 0 = no
static uint32_t bootDownSince = 0;
static uint32_t beginMs = 0;          // millis() at netBegin()
static bool verified = false;         // saved network has connected at least once (wrong-password guard)
static WifiRecovery recovery;         // outage timers: reconnect kicks + last-resort restart

bool netHasSavedCredentials() {
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return false;
  return conf.sta.ssid[0] != 0;
}

// "Verified" = the saved network has connected successfully at least once. It is stored as the SSID
// that connected (NVS namespace "sb", key "okssid"), so saving a different network un-verifies it
// automatically; erasing WiFi clears it explicitly.
static String savedSsid() {
  wifi_config_t conf;
  if (esp_wifi_get_config(WIFI_IF_STA, &conf) != ESP_OK) return String();
  return String((const char *)conf.sta.ssid);
}

static bool loadVerified() {
  Preferences p;
  p.begin("sb", false);   // read-write: opening a missing namespace read-only logs an error
  const String ok = p.isKey("okssid") ? p.getString("okssid", "") : String();   // isKey: no NOT_FOUND log
  p.end();
  return ok.length() > 0 && ok == savedSsid();
}

static void storeVerified(const String &ssid) {
  Preferences p;
  p.begin("sb", false);
  p.putString("okssid", ssid);
  p.end();
}

static void clearVerified() {
  Preferences p;
  p.begin("sb", false);
  p.remove("okssid");
  p.end();
}

static void startPortal() {
  Serial.printf("WiFi: no saved network, opening portal \"%s\" (open, no password)\n", WIFI_AP_SSID);
  wm.setDebugOutput(false);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(0);        // never time out: the board has nothing else to do
  wm.setCaptivePortalEnable(true);     // phones open the setup page by themselves
  wm.setHostname(host);
  wm.setTitle("W2MXL Shack Board");
  std::vector<const char *> menu = {"wifi"};
  wm.setMenu(menu);
  wm.startConfigPortal(WIFI_AP_SSID);  // no password argument = open AP; returns at once (non-blocking)
  portalOpen = true;
}

void netSetHostname(const char *hostname) {
  if (hostname && *hostname) snprintf(host, sizeof host, "%s", hostname);
  WiFi.setHostname(host);
}

void netBegin(const char *hostname) {
  pinMode(PIN_BOOT_BUTTON, INPUT_PULLUP);
  WiFi.persistent(true);
  netSetHostname(hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  beginMs = millis();
  if (netHasSavedCredentials()) {
    verified = loadVerified();
    Serial.printf("WiFi: connecting with saved credentials (background), verified=%d\n", (int)verified);
    WiFi.begin();   // uses the stored network; never opens the portal on its own
  } else {
    startPortal();
  }
}

bool netPortalOpen() { return portalOpen; }
bool netConnected() { return WiFi.status() == WL_CONNECTED; }
uint32_t netConnectedForMs() { return connectedSince ? millis() - connectedSince : 0; }
uint32_t netConnectCount() { return connectCount; }
uint32_t netDownForMs() { return recovery.downForMs(millis()); }

static void (*bootHoldHook)() = nullptr;
void netOnBootHold(void (*fn)()) { bootHoldHook = fn; }

void netEraseAndReboot() {
  Serial.println("WiFi: erasing saved credentials, rebooting into the setup portal");
  clearVerified();
  WiFi.disconnect(true, true);   // wifioff + erase stored network
  esp_wifi_restore();            // belt and braces: factory-reset the WiFi NVS settings
  delay(300);
  ESP.restart();
}

void netLoop() {
  const uint32_t now = millis();

  // ---- BOOT held 5 s: forget WiFi (and, via the hook, the page password) and reboot into the portal
  if (digitalRead(PIN_BOOT_BUTTON) == LOW) {
    if (!bootDownSince) bootDownSince = now ? now : 1;
    else if (now - bootDownSince >= BOOT_HOLD_MS) {
      if (bootHoldHook) bootHoldHook();
      netEraseAndReboot();
    }
  } else {
    bootDownSince = 0;
  }

  // ---- connection bookkeeping
  const bool up = netConnected();
  if (up && !connectedSince) {
    connectedSince = now ? now : 1;
    connectCount = connectCount + 1;   // "WiFi returned": pollers reset backoff and poll at once
    if (!verified) {
      verified = true;   // first successful connect with these credentials
      storeVerified(savedSsid());
      Serial.println("WiFi: network verified (portal will not reopen on outages)");
    }
    Serial.printf("WiFi: connected to \"%s\" ip=%s rssi=%d\n", WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
    if (recovery.downForMs(now))
      Serial.printf("WiFi: back after %us down (%u reconnect attempt(s))\n", (unsigned)(recovery.downForMs(now) / 1000),
                    (unsigned)recovery.reconnects());
  } else if (!up && connectedSince) {
    connectedSince = 0;
    Serial.println("WiFi: connection lost (auto-reconnect is on; own reconnect after 30 s)");
  }

  // ---- wrong-password recovery: saved credentials that have NEVER connected, 3 min after boot
  if (!portalOpen && !verified && !up && now - beginMs >= UNVERIFIED_PORTAL_MS && netHasSavedCredentials()) {
    Serial.println("WiFi: saved network never connected (wrong password?): reopening the setup portal");
    startPortal();
  }

  // ---- outage recovery: auto-reconnect can give up for good when the AP disappears (router reboot), so while the
  // saved network stays down: disconnect + begin every 30 s, restart after 15 min. Never while the portal is open
  // (that includes the never-verified wrong-password portal above). Both calls return quickly (disconnect waits
  // <= 100 ms, begin <= 1 s for the STA to start), far inside the loop task's 30 s watchdog, so no WdtBlocking: that
  // is for the other tasks, which the loop task supervises.
  const bool canAct = !up && !portalOpen && netHasSavedCredentials();
  switch (recovery.update(now, up, canAct)) {
    case WifiAction::Reconnect:
      Serial.printf("WiFi: down %us, reconnect attempt %u (disconnect + begin)\n", (unsigned)(recovery.downForMs(now) / 1000),
                    (unsigned)recovery.reconnects());
      WiFi.disconnect();   // keeps the stored network
      WiFi.begin();        // reconnect with the stored network
      break;
    case WifiAction::Restart:
      Serial.printf("WiFi: down %u min after %u reconnect attempts: restarting\n",
                    (unsigned)(recovery.downForMs(now) / 60000), (unsigned)recovery.reconnects());
      delay(100);   // let the log line out
      ESP.restart();
      break;
    case WifiAction::None: break;
  }

  // ---- captive portal (opened with no saved credentials, or for never-verified ones, see above)
  if (portalOpen) {
    wm.process();
    if (up) {
      // Credentials were entered and worked. Give the phone a few seconds to show WiFiManager's
      // "saved" page, then reboot so everything (hostname, time, TLS) starts from a clean state.
      if (!portalSuccessAt) portalSuccessAt = now ? now : 1;
      else if (now - portalSuccessAt >= 4000) {
        Serial.println("WiFi: setup done, rebooting");
        delay(100);
        ESP.restart();
      }
    } else {
      portalSuccessAt = 0;
    }
  }
}

void netDescribe(char *out, size_t size) {
  snprintf(out, size, "wifi=%s%s ssid=\"%s\" ip=%s rssi=%d saved=%d verified=%d host=%s connects=%u",
           netConnected() ? "up" : "down", portalOpen ? "+portal" : "", WiFi.SSID().c_str(),
           WiFi.localIP().toString().c_str(), netConnected() ? WiFi.RSSI() : 0, (int)netHasSavedCredentials(),
           (int)verified, host, (unsigned)connectCount);
}
