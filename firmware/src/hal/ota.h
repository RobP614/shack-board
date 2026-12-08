#pragma once
// OTA updates with rollback, adapted from the Bills Board ota.*. Runs in its own FreeRTOS task, so the display loop
// never blocks. Decision logic is portable and tested: core/ota_policy.*, core/semver.*.
//
// "One good poll" (ARCHITECTURE sections 5 and 7) is one good relay poll: a feed poll (hal/fetch calls
// otaNoteGoodPoll) or the relay's copy of the channel manifest. The manifest falls back to GitHub direct.
#include <stdint.h>

#include "core/timeutil.h"

void otaBegin();   // call once from setup(), after NVS (Arduino core) and before the main loop

// Channel ("stable"/"beta", system.updateChannel) and the nightly-window time zone (station.tz). Any task.
void otaSetConfig(const char *channel, const TzRule &tz);

// Rollback gate inputs (any task): the new image is marked valid once it has drawn a screen AND had one good poll;
// if that has not happened 20 minutes after boot the image is rolled back.
void otaNoteScreenPresented();
void otaNoteGoodPoll();

// True while a download/flash is running; `pct` is 0..100. The main loop then shows the UPDATING screen.
bool otaUpdating(int *pct);
bool otaPendingVerify();

void otaRequestCheck(bool force);   // serial "u" / "u!" (forces past the attempt limit guards), POST /api/update/check
void otaPrintInfo();                // serial "v": version, channel, partition, OTA state, schedule
