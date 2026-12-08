#pragma once
// The setup page (ARCHITECTURE section 4): the Arduino core's built-in WebServer on port 80 serves the web app, which
// is compiled into the app image gzipped (tools/gen_webassets.py -> webassets_gen.*), and forwards every /api/*
// request to core/api (apiHandle), the same code the simulator runs.
//
// Why the built-in WebServer and not ESPAsyncWebServer: it needs no extra library, and it is driven from the loop
// task (webLoop), so the App and settings are only ever touched by one task: no locks, no races with the renderer.
// One person editing settings is far below what a synchronous server handles. A slow client can hold the loop for at
// most the server's 5 s read timeout, well inside the 30 s watchdog.
//
// Started only once the board is on the home network, never while the WiFi-setup portal (which owns port 80) is
// open. mDNS answers <system.hostname>.local.
#include "core/api.h"

void webBegin(App *app, Platform *platform);   // setup(): remembers the objects; the server starts in webLoop
void webLoop();                                // every loop
void webHostnameChanged();                     // settings saved with a new hostname: restart mDNS
bool webRunning();
