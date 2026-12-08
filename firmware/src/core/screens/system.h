#pragma once
// Screens that are not in the registry (never in rotation): WiFi setup portal, no WiFi, safe mode, OTA progress.
// v2 designs: tools/mockups/v2.py wifi_setup(), no_wifi(), safe_mode(), updating().
#include <stdint.h>

#include "../frame.h"
#include "../settings.h"

constexpr uint32_t SYSTEM_PAGE_MS = 4000;          // WiFi setup: two pages, 4 s each
constexpr uint32_t NO_WIFI_AFTER_MS = 60000;       // the notice starts after the saved network is down this long ...
constexpr uint32_t NO_WIFI_EVERY_MS = 60000;       // ... and shows once a minute ...
constexpr uint32_t NO_WIFI_SHOW_MS = 4000;         // ... for 4 s; the rotation runs in between

void renderWifiSetup(Frame &f, int page, const char *ssid);   // AP open; page 0 what to do, page 1 the network name
void renderNoWifi(Frame &f, uint32_t downMs);                 // "DOWN 5 MIN"
void renderSafeMode(Frame &f, const Settings &s);             // crash guard active
void renderUpdating(Frame &f, int pct);                       // OTA download 0..100
// Splits a network name wider than a row after its last '-' that leaves a fitting first part (v2.py split_word).
// Returns 1 (fits, or no dash) or 2.
int splitName(const char *s, char a[24], char b[24]);
// True while the no-WiFi notice is due: during the first NO_WIFI_SHOW_MS of every NO_WIFI_EVERY_MS once the network
// has been down NO_WIFI_AFTER_MS.
bool noWifiNoticeDue(uint32_t downMs);
