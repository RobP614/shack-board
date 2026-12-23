#pragma once
// Panel self-heal driver (Bills Board main.cpp panelSelfHeal, moved out of main): runs core/panel_reinit.h's PanelHeal
// against the hardware in hal/display.*. Loop task only.
#include <stddef.h>
#include <stdint.h>

#include "core/panel_reinit.h"

// setup(), right after displayBegin(): one test restart (full rebuild) unless in safe mode or there is no panel, then
// a first health check. The test runs before the image can be marked valid (the OTA gate needs a presented screen),
// so if the rebuild path crashes on a newly installed image, the reset rolls it back; on an image that is already
// valid, repeated crashes here reach safe mode, which skips the test.
void panelHealBegin(bool safeMode);
// Every loop, after this pass's frame went to the panel: the 1 s health check, then a restart if one is due.
// Returns true if the display was restarted.
bool panelHealLoop(uint32_t nowMs, const PanelHealBlocks &blocks);

void panelHealRestartNow();              // serial `p` (refused during an OTA download)
void panelHealStress(const char *arg);   // serial `I <n>`
void panelHealPrintHealth();             // serial `k`
void panelHealDescribe(char *out, size_t n);   // one line for serial `s` / `S`
PanelStatus panelHealStatus(uint32_t nowMs);    // /api/status "panel"
