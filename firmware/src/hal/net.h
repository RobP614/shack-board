#pragma once
// WiFi (WiFiManager captive portal "W2MXL-BOARD") and the outage recovery rules. The BOOT button is read by main.cpp
// (core/boot_button.h), which calls netEraseAndReboot() for the BOOT-held reset.
// Adapted from the Bills Board net.*; NTP moved to timekeeper.*. Main-loop task only, except the getters.
#include <stddef.h>
#include <stdint.h>

void netBegin(const char *hostname);   // call once from setup(); hostname from settings (system.hostname)
void netLoop();                  // call every loop(): portal, recovery

bool netPortalOpen();            // captive portal AP is up (WiFi-setup screen; the web server stays off)
bool netSavedNetworkFailed();    // the portal is up because the saved network has never connected (CHECK PASSWORD)
bool netConnected();             // STA is associated and has an IP
uint32_t netConnectedForMs();    // 0 if not connected
uint32_t netConnectCount();      // increments on every (re)connect: pollers reset backoff and poll at once
uint32_t netDownForMs();         // length of the current outage of the saved network (portal closed), 0 if none
bool netHasSavedCredentials();
void netSetHostname(const char *hostname);   // applies at the next connect (mDNS is restarted by web.*)
void netEraseAndReboot();        // erase saved WiFi, reboot into the portal (BOOT 5 s / serial 'W')
void netDescribe(char *out, size_t size);
