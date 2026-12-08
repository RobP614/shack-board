#pragma once
// LittleFS on the "storage" partition (partitions_32mb.csv): the setup web app (uploaded with `pio run -t uploadfs`)
// and /settings.json. A settings file that is not valid JSON is renamed to /settings.bad.json and defaults are used;
// saves go to /settings.tmp first and are then renamed over /settings.json, so a power cut never leaves half a file.
#include <stddef.h>

#include <string>

bool storageBegin();                       // mount (formats the partition only if it cannot be mounted at all)
bool storageMounted();
bool storageReadSettings(std::string &out);   // false = no file
void storageQuarantineSettings();          // /settings.json -> /settings.bad.json (replacing an older one)
bool storageSaveSettings(const std::string &json);
void storageEraseSettings();               // factory reset
bool storageHasWebApp();                   // /index.html or /index.html.gz present
void storageDescribe(char *out, size_t n);
