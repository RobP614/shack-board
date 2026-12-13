#include "storage.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <stdio.h>

#include "core/settings.h"
#include "watchdog.h"

static const char *SETTINGS = "/settings.json";
static const char *SETTINGS_TMP = "/settings.tmp";
static const char *SETTINGS_BAD = "/settings.bad.json";
static bool mounted = false;

bool storageBegin() {
  // Partition label "storage" (not the core's default "spiffs"). formatOnFail = true: a blank (first boot) or corrupt
  // partition is formatted so settings can be saved; the board then starts from default settings.
  mounted = LittleFS.begin(true, "/littlefs", 10, "storage");
  if (!mounted) Serial.println("storage: LittleFS mount FAILED (settings are defaults, not saved)");
  return mounted;
}

bool storageMounted() { return mounted; }

bool storageReadSettings(std::string &out, bool *fromTmp) {
  if (fromTmp) *fromTmp = false;
  if (!mounted) return false;
  const SettingsFile which = settingsFileToLoad(LittleFS.exists(SETTINGS), LittleFS.exists(SETTINGS_TMP));
  if (which == SettingsFile::None) return false;
  const char *path = which == SettingsFile::Tmp ? SETTINGS_TMP : SETTINGS;
  if (which == SettingsFile::Tmp) {
    Serial.printf("storage: %s missing but %s exists (power cut during a save?): loading it\n", SETTINGS, SETTINGS_TMP);
    if (fromTmp) *fromTmp = true;
  }
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  out.clear();
  out.reserve(f.size());
  uint8_t buf[256];
  while (f.available()) {
    const size_t n = f.read(buf, sizeof buf);
    if (!n) break;
    out.append((const char *)buf, n);
  }
  f.close();
  return true;
}

void storageQuarantineSettings(bool fromTmp) {
  if (!mounted) return;
  const char *path = fromTmp ? SETTINGS_TMP : SETTINGS;
  LittleFS.remove(SETTINGS_BAD);
  if (!LittleFS.rename(path, SETTINGS_BAD)) LittleFS.remove(path);
  Serial.printf("storage: unreadable %s kept as %s; using defaults\n", path, SETTINGS_BAD);
}

bool storageSaveSettings(const std::string &json) {
  if (!mounted) return false;
  wdtFeed();   // loop task: a few-KB write takes milliseconds; feed so it never eats into the 30 s deadline
  File f = LittleFS.open(SETTINGS_TMP, "w");
  if (!f) return false;
  const size_t n = f.write((const uint8_t *)json.data(), json.size());
  f.close();
  if (n != json.size()) {
    LittleFS.remove(SETTINGS_TMP);
    return false;
  }
  // LittleFS rename() replaces an existing target atomically. UNVERIFIED on this core version: if it refuses, fall
  // back to remove + rename (a power cut in that gap leaves only settings.tmp, which the next save overwrites).
  if (LittleFS.rename(SETTINGS_TMP, SETTINGS)) return true;
  LittleFS.remove(SETTINGS);
  return LittleFS.rename(SETTINGS_TMP, SETTINGS);
}

void storageEraseSettings() {
  if (!mounted) return;
  LittleFS.remove(SETTINGS);
  LittleFS.remove(SETTINGS_TMP);
  LittleFS.remove(SETTINGS_BAD);
}

// ---------------------------------------------------------------- /logbook.json
static const char *LOGBOOK = "/logbook.json";
static const char *LOGBOOK_TMP = "/logbook.tmp";
static const char *LOGBOOK_BAD = "/logbook.bad.json";

bool storageReadLogbook(std::string &out) {
  if (!mounted) return false;
  const SettingsFile which = settingsFileToLoad(LittleFS.exists(LOGBOOK), LittleFS.exists(LOGBOOK_TMP));
  if (which == SettingsFile::None) return false;
  File f = LittleFS.open(which == SettingsFile::Tmp ? LOGBOOK_TMP : LOGBOOK, "r");
  if (!f) return false;
  out.clear();
  uint8_t buf[256];
  while (f.available()) {
    const size_t n = f.read(buf, sizeof buf);
    if (!n) break;
    out.append((const char *)buf, n);
  }
  f.close();
  return true;
}

void storageQuarantineLogbook() {
  if (!mounted) return;
  LittleFS.remove(LOGBOOK_BAD);
  if (!LittleFS.rename(LOGBOOK, LOGBOOK_BAD) && !LittleFS.rename(LOGBOOK_TMP, LOGBOOK_BAD)) {
    LittleFS.remove(LOGBOOK);
    LittleFS.remove(LOGBOOK_TMP);
  }
  Serial.printf("storage: unreadable %s kept as %s; counting from 0\n", LOGBOOK, LOGBOOK_BAD);
}

bool storageSaveLogbook(const std::string &json) {
  if (!mounted) return false;
  wdtFeed();
  File f = LittleFS.open(LOGBOOK_TMP, "w");
  if (!f) return false;
  const size_t n = f.write((const uint8_t *)json.data(), json.size());
  f.close();
  if (n != json.size()) {
    LittleFS.remove(LOGBOOK_TMP);
    return false;
  }
  if (LittleFS.rename(LOGBOOK_TMP, LOGBOOK)) return true;
  LittleFS.remove(LOGBOOK);
  return LittleFS.rename(LOGBOOK_TMP, LOGBOOK);
}

void storageEraseLogbook() {
  if (!mounted) return;
  LittleFS.remove(LOGBOOK);
  LittleFS.remove(LOGBOOK_TMP);
  LittleFS.remove(LOGBOOK_BAD);
}

void storageDescribe(char *out, size_t n) {
  if (!mounted) {
    snprintf(out, n, "storage: not mounted");
    return;
  }
  snprintf(out, n, "storage: LittleFS %u / %u KB used, settings %s", (unsigned)(LittleFS.usedBytes() / 1024),
           (unsigned)(LittleFS.totalBytes() / 1024), LittleFS.exists(SETTINGS) ? "saved" : "defaults");
}
