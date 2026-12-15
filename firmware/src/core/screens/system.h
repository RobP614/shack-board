#pragma once
// Screens that are not in the registry (never in rotation): WiFi setup portal, no WiFi, safe mode, OTA progress, the
// setup page address and the BOOT-button reset countdown.
// v2 designs: tools/mockups/v2.py wifi_setup(), wifi_failed(), no_wifi(), safe_mode(), updating(), address(), boot_hold(), resetting().
#include <stdint.h>

#include "../frame.h"
#include "../settings.h"

constexpr uint32_t SYSTEM_PAGE_MS = 4000;          // WiFi setup: two pages, 4 s each
constexpr uint32_t NO_WIFI_AFTER_MS = 60000;       // the notice starts after the saved network is down this long ...
constexpr uint32_t NO_WIFI_EVERY_MS = 60000;       // ... and shows once a minute ...
constexpr uint32_t NO_WIFI_SHOW_MS = 4000;         // ... for 4 s; the rotation runs in between
constexpr uint32_t ADDRESS_SHOW_MS = 10000;        // the address screen: 10 s ...
constexpr uint32_t ADDRESS_PAGE_MS = 5000;         // ... two pages (name, IP), 5 s each
constexpr uint32_t BOOT_SHORT_MAX_MS = 1000;       // BOOT released before this: a short press (shows the address);
                                                   // held longer: the reset countdown shows
constexpr uint32_t RESETTING_SHOW_MS = 1500;       // RESETTING stays up this long before the reset happens

void renderWifiSetup(Frame &f, int page, const char *ssid);   // AP open; page 0 what to do, page 1 the network name
// The portal is open because the saved network has never connected (core/new_wifi.h; v2.py wifi_failed):
// "WIFI FAILED / CHECK THE / PASSWORD", shown before the two renderWifiSetup pages.
void renderWifiFailed(Frame &f);
// Page `p` of the WiFi setup overlay (SYSTEM_PAGE_MS each): savedFailed = WIFI FAILED, then the two setup pages.
void renderWifiSetupPage(Frame &f, int p, bool savedFailed, const char *ssid);
void renderNoWifi(Frame &f, uint32_t downMs);                 // "DOWN 5 MIN"
void renderSafeMode(Frame &f, const Settings &s);             // crash guard active
void renderUpdating(Frame &f, int pct);                       // OTA download 0..100
// Setup page address: page 0 "SETUP PAGE" + the name (upper case) over ".LOCAL", page 1 "IP ADDRESS" + the IP (split
// after its second dot when wider than a row). `host` is the bare name ("w2mxl").
void renderAddress(Frame &f, int page, const char *host, const char *ip);
// The name page is left out when the name is wider than a row: a cut name would be a wrong address.
bool addressNameFits(const char *host);
// The page on the panel `msIn` after the address screen started (0 name, 1 IP).
int addressPage(uint32_t msIn, const char *host);
// BOOT held `heldMs` (counting down to holdMs): "HOLD TO / RESET WIFI / 3 SECONDS".
void renderBootHold(Frame &f, uint32_t heldMs, uint32_t holdMs);
void renderResetting(Frame &f);                               // "RESETTING / WIFI AND / PASSWORD"
// The third quick power-cycle (core/quick_power.h; v2.py power_reset): "WIFI RESET / POWERED ON / 3 TIMES".
void renderPowerReset(Frame &f);
// BOOT pressed twice (v2.py pin_notice): "PINNED / SCREEN / FOR 1 HOUR" or "UNPINNED / BACK TO THE / ROTATION".
constexpr uint32_t PIN_NOTICE_MS = 2000;
void renderPinNotice(Frame &f, bool pinned);
// Splits a network name wider than a row after its last '-' that leaves a fitting first part (v2.py split_word).
// Returns 1 (fits, or no dash) or 2.
int splitName(const char *s, char a[24], char b[24]);
// True while the no-WiFi notice is due: during the first NO_WIFI_SHOW_MS of every NO_WIFI_EVERY_MS once the network
// has been down NO_WIFI_AFTER_MS.
bool noWifiNoticeDue(uint32_t downMs);
