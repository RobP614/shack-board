#pragma once
// OTA decision logic, ported from the Bills Board (model/ota_policy). Portable and injectable (no Arduino headers,
// no clock reads): manifest validation, "should we update now?", the nightly window and the rollback gate.
// hal/ota.cpp wires these to WiFi, Update.h and the real clock.
//
// Changes from Bills: no game/kickoff guards; the nightly window is in station.tz (a TzRule) instead of a
// hard-coded Eastern time; "one good poll" is one good relay poll (a feed or the relay's manifest copy).
#include <stddef.h>
#include <stdint.h>

#include "timeutil.h"

// ---- Manifest: {"version","url","sha256"[,"now"]} -----------------------------------------------------
struct OtaManifest {
  char version[64] = "";
  char url[300] = "";
  char sha256[65] = "";   // 64 lowercase hex chars
  bool now = false;       // owner's "update now" switch: true only when the JSON has "now": true (a boolean)
};

enum class ManifestError : uint8_t { None, BadJson, BadVersion, BadUrl, BadSha };
// Valid = JSON object, "version" is SemVer 2.0, "url" is https:// with a host (no spaces, < 300 chars),
// "sha256" is exactly 64 hex chars (normalised to lowercase). Unknown fields are ignored. `out` only on success.
ManifestError parseOtaManifest(const char *json, size_t len, OtaManifest &out);
const char *manifestErrorName(ManifestError e);
// OTA_MANIFEST_BASE + channel + ".json"; channel must be "stable" or "beta" (anything else -> "stable").
void otaManifestUrl(const char *channel, char *out, size_t n);
// Phase 2: the relay proxies the manifest. relayBase + "/v1/firmware/" + channel + ".json" (same channel rule).
void otaRelayManifestUrl(const char *relayBase, const char *channel, char *out, size_t n);
// The relay copy is used only when it answered 2xx with a manifest that parses; anything else (non-2xx such as the
// 503 it gives before the channels release exists, a transport error, bad JSON) -> fetch GitHub directly.
// A relay 2xx with any JSON body also counts as this cycle's good relay poll (for the rollback gate).
bool otaUseGithubFallback(int relayStatus, ManifestError relayParse);

// ---- Should we update now? --------------------------------------------------------------------------
enum class OtaVerdict : uint8_t {
  Update,
  UpToDate,              // manifest version is not newer than the running one
  SkipTooManyFailures,   // that exact version was installed OTA_MAX_ATTEMPTS times and never validated
  SkipPollFailed,        // the poll of this cycle (manifest fetch) failed: do not start a download
  SkipNotUrgent,         // update-now check: the manifest has no "now": true (wait for the nightly check)
  SkipPendingVerify,     // update-now check: the running image has not validated yet
  SkipDownloadFailures,  // update-now check: this version's download failed OTA_NOW_MAX_DL_FAILS times this boot
};
const char *otaVerdictName(OtaVerdict v);

struct OtaContext {
  const char *currentVersion = "";
  int failedAttempts = 0;        // installs of the manifest version that never validated
  bool lastPollGood = false;     // the poll of this cycle succeeded
  bool force = false;            // serial "u!": skip every guard below (never the version check)
};
OtaVerdict otaDecide(const OtaManifest &m, const OtaContext &c);

// Owner "update now" switch (every OTA_NOW_INTERVAL_MS, any time of day): only when the manifest has now:true AND
// the version is newer AND it has not used up OTA_MAX_ATTEMPTS installs AND the running image is not pending verify
// AND this boot has not failed to download it OTA_NOW_MAX_DL_FAILS times AND the poll of this cycle was good.
struct OtaNowContext {
  const char *currentVersion = "";
  int failedAttempts = 0;
  int downloadFailures = 0;
  bool pendingVerify = false;
  bool lastPollGood = false;
};
OtaVerdict otaDecideNow(const OtaManifest &m, const OtaNowContext &c);
uint32_t otaNowCheckDelayMs(uint32_t random);   // OTA_NOW_INTERVAL_MS + 0..OTA_NOW_JITTER_MAX_MS

// ---- Nightly schedule (local time in station.tz) ------------------------------------------------------
int otaNightKey(int64_t now, const TzRule &tz);   // YYYYMMDD local
int otaPickJitter(uint32_t random);               // 0..OTA_JITTER_MAX_S seconds
// Due from 03:00 + jitter until OTA_WINDOW_END_MIN (04:30) local, once per date; after a failed attempt it is due
// again OTA_RETRY_MS later. `lastFailedAttempt` is its epoch (0 = none).
bool otaCheckDue(int64_t now, const TzRule &tz, int jitterSec, int lastDoneNightKey, int64_t lastFailedAttempt = 0);

// ---- Install attempts (NVS on the board; the OLD image counts before it reboots into the new one) ---------
struct OtaAttempts {
  char version[64] = "";
  int count = 0;
};
int otaAttemptCount(const OtaAttempts &a, const char *version);
void otaAttemptRecord(OtaAttempts &a, const char *version);
void otaAttemptClear(OtaAttempts &a);

// ---- Retry interval for feeds ---------------------------------------------------------------------------
// Exponential backoff (BACKOFF_MIN_S, doubling, capped at BACKOFF_MAX_S) after `fails` consecutive failures.
// While the running image is pending verify it is capped at PENDING_VERIFY_BACKOFF_MAX_S.
uint32_t pollBackoffSeconds(int fails, bool pendingVerify);

// ---- Rollback validation gate -------------------------------------------------------------------------
// A freshly flashed image (pending verify) is marked valid only after it has presented a screen AND got one good
// poll; if that has not happened OTA_VALIDATE_TIMEOUT_MS after boot it is rolled back.
class RollbackGate {
 public:
  enum class Action : uint8_t { Wait, Validate, Revert };
  void begin(uint32_t nowMs, bool pendingVerify, bool neverValidate);
  void screenPresented() { screen_ = true; }
  void goodPoll() { poll_ = true; }
  Action update(uint32_t nowMs);   // Validate / Revert are returned once; afterwards Wait
  bool pending() const { return pending_; }
  bool screenSeen() const { return screen_; }
  bool pollSeen() const { return poll_; }

 private:
  bool pending_ = false;
  bool never_ = false;
  bool screen_ = false;
  bool poll_ = false;
  uint32_t startMs_ = 0;
};
