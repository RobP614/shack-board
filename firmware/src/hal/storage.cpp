#include "storage.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <stdio.h>

#include "watchdog.h"

static const char *SETTINGS = "/settings.json";
static const char *SETTINGS_TMP = "/settings.tmp";
static const char *SETTINGS_BAD = "/settings.bad.json";
static bool mounted = false;

bool storageBegin() {
  // Partition label "storage" (not the core's default "spiffs"). formatOnFail = true: a blank or corrupt partition is
  // formatted so settings can still be saved; the web app then needs `pio run -t uploadfs` (or an OTA-era refresh).
  mounted = LittleFS.begin(true, "/littlefs", 10, "storage");
  if (!mounted) Serial.println("storage: LittleFS mount FAILED (settings are defaults, not saved)");
  return mounted;
}

bool storageMounted() { return mounted; }

bool storageReadSettings(std::string &out) {
  if (!mounted || !LittleFS.exists(SETTINGS)) return false;
  File f = LittleFS.open(SETTINGS, "r");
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

void storageQuarantineSettings() {
  if (!mounted) return;
  LittleFS.remove(SETTINGS_BAD);
  if (!LittleFS.rename(SETTINGS, SETTINGS_BAD)) LittleFS.remove(SETTINGS);
  Serial.printf("storage: unreadable %s kept as %s; using defaults\n", SETTINGS, SETTINGS_BAD);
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

bool storageHasWebApp() { return mounted && (LittleFS.exists("/index.html") || LittleFS.exists("/index.html.gz")); }

void storageDescribe(char *out, size_t n) {
  if (!mounted) {
    snprintf(out, n, "storage: not mounted");
    return;
  }
  snprintf(out, n, "storage: LittleFS %u / %u KB used, settings %s, web app %s", (unsigned)(LittleFS.usedBytes() / 1024),
           (unsigned)(LittleFS.totalBytes() / 1024), LittleFS.exists(SETTINGS) ? "saved" : "defaults",
           storageHasWebApp() ? "present" : "MISSING (pio run -e dev -t uploadfs)");
}
