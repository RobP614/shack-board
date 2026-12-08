#pragma once
// Screens that are not in the registry (never in rotation): WiFi setup portal, safe mode, OTA progress.
#include "../frame.h"
#include "../settings.h"

void renderWifiSetup(Frame &f);                    // AP "W2MXL-BOARD" is open
void renderSafeMode(Frame &f, const Settings &s);  // crash guard active
void renderUpdating(Frame &f, int pct);            // OTA download 0..100
