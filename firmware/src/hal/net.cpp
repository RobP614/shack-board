// Adapted from the Bills Board net.cpp (same portal flow and recovery rules; NTP moved to timekeeper.cpp).
#include "net.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_wifi.h>

#include "config.h"
#include "core/new_wifi.h"
#include "core/wifi_recovery.h"

static WiFiManager wm;
static bool portalOpen = false;
static char host[33] = "w2mxl-board";
static volatile uint32_t connectCount = 0;
static uint32_t connectedSince = 0;   // millis() when the current connection started, 0 = not connected
static uint32_t portalSuccessAt = 0;  // millis() when the portal flow got a connection, 0 = no
static NewWifiGuard newWifi;          // unverified credentials: portal after NEW_WIFI_GIVEUP_MS, unused portal -> retry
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

// Shown above the "Configure WiFi" button when the portal opened because the saved network never connected.
static const char FAILED_NOTE[] =
    "<p>The saved Wi-Fi network did not connect. Check the password, and that the network is 2.4 GHz "
    "(the board cannot use 5 GHz). Tap Configure WiFi, choose the network and type its password again.</p>";

// savedFailed = the saved network has never connected (core/new_wifi.h); else first setup (no saved network). Either
// way the saved network, the page password and all settings are kept.
static void startPortal(bool savedFailed) {
  if (savedFailed)
    Serial.printf("WiFi: saved network \"%s\" has never connected (wrong password? 5 GHz?): opening portal \"%s\"\n",
                  savedSsid().c_str(), WIFI_AP_SSID);
  else
    Serial.printf("WiFi: no saved network, opening portal \"%s\" (open, no password)\n", WIFI_AP_SSID);
  wm.setDebugOutput(false);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(0);        // no library timeout: newWifi closes an unused portal for a saved network
  wm.setCaptivePortalEnable(true);     // phones open the setup page by themselves
  wm.setSaveConnectTimeout(WIFI_SAVE_CONNECT_TIMEOUT_S);   // a save blocks this (loop) task: stay inside the watchdog
  wm.setHostname(host);
  wm.setTitle("W2MXL Shack Board");
  wm.setCustomMenuHTML(FAILED_NOTE);   // shown only when "custom" is in the menu
  std::vector<const char *> menu = {"wifi"};
  if (savedFailed) menu.insert(menu.begin(), "custom");
  wm.setMenu(menu);
  wm.startConfigPortal(WIFI_AP_SSID);  // no password argument = open AP; returns at once (non-blocking)
  portalOpen = true;
  portalSuccessAt = 0;
}

// Nobody used the portal (core/new_wifi.h): close it and try the saved network again.
static void closePortalAndRetry() {
  Serial.printf("WiFi: setup portal not used, closing it and trying \"%s\" again\n", savedSsid().c_str());
  wm.stopConfigPortal();   // AP off, back to STA (WiFiManager waits ~1 s)
  portalOpen = false;
  portalSuccessAt = 0;
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();       // keeps the stored network
  WiFi.begin();            // the stored network
}

void netSetHostname(const char *hostname) {
  if (hostname && *hostname) snprintf(host, sizeof host, "%s", hostname);
  WiFi.setHostname(host);
}

void netBegin(const char *hostname) {
  WiFi.persistent(true);
  netSetHostname(hostname);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  if (netHasSavedCredentials()) {
    newWifi.begin(loadVerified());
    Serial.printf("WiFi: connecting with saved credentials (background), verified=%d\n", (int)newWifi.verified());
    WiFi.begin();   // uses the stored network; the portal comes back only for a network that has never connected
  } else {
    newWifi.begin(false);
    startPortal(false);
  }
}

bool netPortalOpen() { return portalOpen; }
bool netSavedNetworkFailed() { return portalOpen && newWifi.savedNetworkFailed(); }
bool netConnected() { return WiFi.status() == WL_CONNECTED; }
uint32_t netConnectedForMs() { return connectedSince ? millis() - connectedSince : 0; }
uint32_t netConnectCount() { return connectCount; }
uint32_t netDownForMs() { return recovery.downForMs(millis()); }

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

  // ---- connection bookkeeping
  const bool up = netConnected();
  if (up && !connectedSince) {
    connectedSince = now ? now : 1;
    connectCount = connectCount + 1;   // "WiFi returned": pollers reset backoff and poll at once
    Serial.printf("WiFi: connected to \"%s\" ip=%s rssi=%d\n", WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
    if (recovery.downForMs(now))
      Serial.printf("WiFi: back after %us down (%u reconnect attempt(s))\n", (unsigned)(recovery.downForMs(now) / 1000),
                    (unsigned)recovery.reconnects());
  } else if (!up && connectedSince) {
    connectedSince = 0;
    Serial.println("WiFi: connection lost (auto-reconnect is on; own reconnect after 30 s)");
  }

  // ---- new credentials (core/new_wifi.h): a saved network that has NEVER connected (wrong password, 5 GHz only)
  // gets NEW_WIFI_GIVEUP_MS, then the portal opens; an unused portal closes again and the saved network is retried.
  // Once the network has connected, never again: outages of a verified network are the recovery's below.
  const bool saved = netHasSavedCredentials();
  const bool phone = portalOpen && WiFi.softAPgetStationNum() > 0;
  switch (newWifi.update(now, up, saved, portalOpen, phone)) {
    case NewWifiAction::Verified:
      storeVerified(savedSsid());
      Serial.println("WiFi: network verified (the portal will not reopen on outages)");
      break;
    case NewWifiAction::OpenPortal: startPortal(true); break;
    case NewWifiAction::ClosePortal: closePortalAndRetry(); break;
    case NewWifiAction::None: break;
  }

  // ---- outage recovery: auto-reconnect can give up for good when the AP disappears (router reboot), so while the
  // saved network stays down: disconnect + begin every 30 s, restart after 15 min. Never while the portal is open
  // (that includes the portal for never-verified credentials above). Both calls return quickly (disconnect waits
  // <= 100 ms, begin <= 1 s for the STA to start), far inside the loop task's 30 s watchdog, so no WdtBlocking: that
  // is for the other tasks, which the loop task supervises.
  const bool canAct = !up && !portalOpen && saved;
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
  snprintf(out, size, "wifi=%s%s ssid=\"%s\" ip=%s rssi=%d saved=%d verified=%d host=%s connects=%u reopens=%u",
           netConnected() ? "up" : "down", portalOpen ? (netSavedNetworkFailed() ? "+portal(saved failed)" : "+portal") : "",
           WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), netConnected() ? WiFi.RSSI() : 0,
           (int)netHasSavedCredentials(), (int)newWifi.verified(), host, (unsigned)connectCount,
           (unsigned)newWifi.reopens());
}
