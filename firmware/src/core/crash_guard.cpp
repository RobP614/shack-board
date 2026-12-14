#include "crash_guard.h"

#include <stddef.h>
#include <string.h>

static const uint32_t MAGIC = 0x53425247;   // "SBRG"

static_assert(offsetof(CrashRecord, check) + sizeof(uint32_t) == sizeof(CrashRecord), "no tail padding");
static_assert(CRASH_LIMIT >= 1 && CRASH_LIMIT <= 8, "CRASH_LIMIT");

const char *resetReasonName(ResetReason r) {
  switch (r) {
    case ResetReason::Unknown: return "UNKNOWN";
    case ResetReason::PowerOn: return "POWERON";
    case ResetReason::External: return "EXTERNAL";
    case ResetReason::Software: return "SOFTWARE";
    case ResetReason::Panic: return "PANIC";
    case ResetReason::IntWdt: return "INT_WDT";
    case ResetReason::TaskWdt: return "TASK_WDT";
    case ResetReason::Wdt: return "WDT";
    case ResetReason::DeepSleep: return "DEEPSLEEP";
    case ResetReason::Brownout: return "BROWNOUT";
    case ResetReason::Other: return "OTHER";
  }
  return "?";
}

bool resetIsAbnormal(ResetReason r) {
  return r == ResetReason::Panic || r == ResetReason::IntWdt || r == ResetReason::TaskWdt || r == ResetReason::Wdt ||
         r == ResetReason::Brownout;
}

bool resetClearsHistory(ResetReason r) { return r == ResetReason::PowerOn || r == ResetReason::External; }

uint32_t crashFwHash(const char *v) {   // FNV-1a
  uint32_t h = 2166136261u;
  for (; v && *v; v++) h = (h ^ (uint8_t)*v) * 16777619u;
  return h;
}

static uint32_t checksum(const CrashRecord &r) {
  const uint8_t *p = (const uint8_t *)&r;
  uint32_t h = 2166136261u ^ 0x5B0A;
  for (size_t i = 0; i < offsetof(CrashRecord, check); i++) h = (h ^ p[i]) * 16777619u;
  return h;
}

static void seal(CrashRecord &r) { r.check = checksum(r); }

bool crashRecordValid(const CrashRecord &r) {
  return r.magic == MAGIC && r.check == checksum(r) && r.nCrash <= CRASH_LIMIT;
}

static uint32_t lastCrashS(const CrashRecord &r) { return r.nCrash ? r.crashS[r.nCrash - 1] : 0; }

static int recent(const CrashRecord &r, uint32_t nowS) {
  int n = 0;
  for (int i = 0; i < r.nCrash; i++)
    if (nowS - r.crashS[i] <= CRASH_WINDOW_S) n++;
  return n;
}

CrashBootResult crashGuardBoot(CrashRecord &r, ResetReason reason, uint32_t fwHash) {
  CrashBootResult res;
  res.abnormal = resetIsAbnormal(reason);
  res.brownout = reason == ResetReason::Brownout;

  if (resetClearsHistory(reason) || !crashRecordValid(r) || r.fwHash != fwHash) {
    memset(&r, 0, sizeof r);
    r.magic = MAGIC;
    r.fwHash = fwHash;
    res.recordReset = true;
  } else {
    r.accumS += r.aliveS;   // the previous boot's running time
  }
  r.aliveS = 0;
  r.lastReason = (uint8_t)reason;

  if (res.abnormal) {
    if (r.nCrash == CRASH_LIMIT) {   // keep the newest CRASH_LIMIT
      memmove(&r.crashS[0], &r.crashS[1], sizeof(uint32_t) * (CRASH_LIMIT - 1));
      r.nCrash--;
    }
    r.crashS[r.nCrash++] = r.accumS;
    r.abnormalTotal++;
  }

  res.recentCrashes = recent(r, r.accumS);
  if (res.recentCrashes >= CRASH_LIMIT) {
    if (!r.safe) {
      r.safe = 1;
      r.safeEntries++;
      res.enteredNow = true;
    }
  } else if (r.safe && r.accumS - lastCrashS(r) >= SAFE_EXIT_S) {
    r.safe = 0;
    r.nCrash = 0;
  }
  res.safe = r.safe != 0;
  seal(r);
  return res;
}

bool crashGuardTick(CrashRecord &r, uint32_t uptimeS) {
  r.aliveS = uptimeS;
  bool exited = false;
  if (r.safe && r.accumS + uptimeS - lastCrashS(r) >= SAFE_EXIT_S) {
    r.safe = 0;
    r.nCrash = 0;
    exited = true;
  }
  seal(r);
  return exited;
}

void crashNoteHealRestart(CrashRecord &r, uint8_t reason, uint32_t uptimeS) {
  if (reason < 1 || reason > 2) return;
  r.aliveS = uptimeS;
  uint32_t at = r.accumS + uptimeS;
  r.healAtS[reason - 1] = at ? at : 1;   // 0 means never
  r.healTotal++;
  r.healPending = reason;
  seal(r);
}

uint32_t crashSinceHealS(const CrashRecord &r, uint8_t reason, uint32_t uptimeS) {
  if (reason < 1 || reason > 2 || !r.healAtS[reason - 1]) return UINT32_MAX;
  const uint32_t now = r.accumS + uptimeS;
  const uint32_t at = r.healAtS[reason - 1];
  return now >= at ? now - at : 0;
}

uint8_t crashTakeHealPending(CrashRecord &r) {
  const uint8_t v = r.healPending;
  if (v) {
    r.healPending = 0;
    seal(r);
  }
  return v;
}

uint32_t crashSafeRemainingS(const CrashRecord &r, uint32_t uptimeS) {
  if (!r.safe) return 0;
  const uint32_t since = r.accumS + uptimeS - lastCrashS(r);
  return since >= SAFE_EXIT_S ? 0 : SAFE_EXIT_S - since;
}
