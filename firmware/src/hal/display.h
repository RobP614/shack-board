#pragma once
// HUB75 panel (double-buffered), copied from the Bills Board display.*. The app draws into a portable Frame and
// calls displayPresent() once per change; ROTATE_180 is applied there. Call only from the loop task.
#include <stddef.h>
#include <stdint.h>

#include "core/frame.h"
#include "core/panel_reinit.h"

bool displayBegin();
// A panel object exists (false: displayBegin failed, or a rebuild left none; displayRestart tries again).
bool displayReady();
void setBrightnessCapped(uint8_t b);   // clamps to BRIGHTNESS_CAP
void setBrightnessRaw(uint8_t b);      // bypasses the cap: calibration only
uint8_t currentBrightness();

// Copies every pixel of `f` into the back buffer, then flips: no visible tearing/flicker. Also keeps a copy (PSRAM)
// so a restart can redraw it.
void displayPresent(const Frame &f);

// Panel self-heal (core/panel_reinit.h, Bills Board). Loop task only.
struct PanelRestartResult {
  bool ok = false;        // a panel is running afterwards
  bool rebuilt = false;   // torn down and rebuilt (false: in place because memory was low, or failure)
  uint32_t darkUs = 0;    // output stopped -> running again (the only time the panel is dark)
  uint32_t totalUs = 0;   // including the redraw of the last frame
};
const char *panelResultName(const PanelRestartResult &r);   // "rebuilt" / "in place" / "failed"
// Full display restart: deletes the panel object (frees frame buffers, DMA descriptors, the GDMA channel; LCD_CAM is
// clock-gated and reset), builds a new one (FM6126A init, LCD_CAM + GDMA setup, fresh buffers), restores the
// brightness and redraws the last presented frame. Checked before anything is freed: if internal DMA memory is short
// it restarts in place instead (no allocation), so the existing panel is kept. A failed build is retried once; if
// there is still no panel, every display call stays a no-op and the next restart (health check: within about a
// minute) tries again. If there is no panel it tries to build one. `kind` is counted only.
PanelRestartResult displayRestart(PanelRestartKind kind);
// Cheap register check (no allocation, about 30 register reads): LCD_CAM clock on and out of reset, LCD transfer
// running, data out enabled, every HUB75 pin still routed (GPIO matrix + IO_MUX) to the LCD signal the library
// assigned. false + a short reason in `why` if anything is off (or there is no panel).
bool displayHealthy(char *why, size_t n);

struct PanelRestartStats {
  uint32_t restarts = 0;   // all restarts since boot
  uint32_t timer = 0, health = 0, manual = 0;
  uint32_t inPlace = 0;    // done in place (low memory)
  uint32_t failures = 0;   // restarts that left no panel
  uint32_t lastDarkUs = 0, maxDarkUs = 0;
};
PanelRestartStats displayRestartStats();

// Dev builds only (SB_DEV_TOOLS, serial K / J): 1 = take the OE pin away from LCD_CAM and hold it high (panel dark,
// DMA keeps running: the health check must restart within about 2 s); 2 = rewrite the FM6126A registers with the
// output-enable bit cleared (panel dark, invisible to the health check: the 5-minute timer or `p` must fix it).
void displayInjectFault(int kind);
