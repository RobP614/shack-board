#pragma once
// LittleFS on the "storage" partition (partitions_32mb.csv): /settings.json (and later feed caches). Nothing is ever
// uploaded into it (the setup page is in the app image), so no reflash or OTA update can wipe the settings.
// A settings file that is not valid JSON is renamed to /settings.bad.json and defaults are used; saves go to
// /settings.tmp first and are then renamed over /settings.json, so a power cut never leaves half a file. If a power
// cut hits the remove + rename fallback, only /settings.tmp exists: it is loaded (core settingsFileToLoad).
#include <stddef.h>

#include <string>

bool storageBegin();                       // mount (formats the partition only if it cannot be mounted at all)
bool storageMounted();
// false = no file. `fromTmp` = the settings came from /settings.tmp (caller saves them back to /settings.json).
bool storageReadSettings(std::string &out, bool *fromTmp = nullptr);
// The unreadable file (/settings.json, or /settings.tmp if that was loaded) -> /settings.bad.json (replacing an older one).
void storageQuarantineSettings(bool fromTmp = false);
bool storageSaveSettings(const std::string &json);
void storageEraseSettings();               // factory reset
void storageDescribe(char *out, size_t n);

// /logbook.json (core/logbook.h): same atomic tmp + rename and quarantine (/logbook.bad.json) as the settings.
// Only a factory reset erases it (storageEraseLogbook); the BOOT hold and OTA never touch it.
bool storageReadLogbook(std::string &out);
void storageQuarantineLogbook();
bool storageSaveLogbook(const std::string &json);
void storageEraseLogbook();
