#include "semver.h"

#include <string.h>

static bool isDigit(char c) { return c >= '0' && c <= '9'; }
static bool isIdChar(char c) { return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-'; }

// Reads a numeric core field (no leading zeros, at most 9 digits so it fits uint32_t).
static bool readNumber(const char *&p, uint32_t &out) {
  if (!isDigit(*p)) return false;
  if (*p == '0' && isDigit(p[1])) return false;
  uint32_t v = 0;
  int n = 0;
  while (isDigit(*p)) {
    if (++n > 9) return false;
    v = v * 10 + (uint32_t)(*p - '0');
    p++;
  }
  out = v;
  return true;
}

// Dot-separated identifiers of [0-9A-Za-z-]+. When `noLeadingZero`, an all-digit identifier may not have
// a leading zero (pre-release rule; build metadata allows it).
static bool readIdentifiers(const char *&p, bool noLeadingZero, char *copy, size_t copySize) {
  size_t n = 0;
  for (;;) {
    const char *start = p;
    bool numeric = true;
    while (isIdChar(*p)) {
      if (!isDigit(*p)) numeric = false;
      p++;
    }
    if (p == start) return false;   // empty identifier
    if (noLeadingZero && numeric && *start == '0' && p - start > 1) return false;
    if (copy) {
      if (n + (size_t)(p - start) + 1 >= copySize) return false;
      memcpy(copy + n, start, (size_t)(p - start));
      n += (size_t)(p - start);
    }
    if (*p == '.') {
      p++;
      if (copy) {
        if (n + 1 >= copySize) return false;
        copy[n++] = '.';
      }
      continue;
    }
    break;
  }
  if (copy) copy[n] = 0;
  return true;
}

bool semverParse(const char *s, SemVer &out) {
  if (!s) return false;
  SemVer v;
  const char *p = s;
  if (!readNumber(p, v.major) || *p++ != '.') return false;
  if (!readNumber(p, v.minor) || *p++ != '.') return false;
  if (!readNumber(p, v.patch)) return false;
  if (*p == '-') {
    p++;
    if (!readIdentifiers(p, true, v.pre, sizeof v.pre)) return false;
  }
  if (*p == '+') {
    p++;
    if (!readIdentifiers(p, false, nullptr, 0)) return false;
  }
  if (*p != 0) return false;
  out = v;
  return true;
}

static bool allDigits(const char *s, size_t n) {
  for (size_t i = 0; i < n; i++)
    if (!isDigit(s[i])) return false;
  return n > 0;
}

// Compare one pre-release identifier of length an / bn.
static int compareIdentifier(const char *a, size_t an, const char *b, size_t bn) {
  const bool aNum = allDigits(a, an), bNum = allDigits(b, bn);
  if (aNum && bNum) {   // numeric: no leading zeros, so a longer number is larger; same length = lexical
    if (an != bn) return an < bn ? -1 : 1;
    return memcmp(a, b, an) < 0 ? -1 : (memcmp(a, b, an) > 0 ? 1 : 0);
  }
  if (aNum) return -1;   // numeric identifiers sort before alphanumeric ones
  if (bNum) return 1;
  const size_t n = an < bn ? an : bn;
  const int c = memcmp(a, b, n);
  if (c) return c < 0 ? -1 : 1;
  if (an == bn) return 0;
  return an < bn ? -1 : 1;
}

static int cmpU32(uint32_t a, uint32_t b) { return a < b ? -1 : (a > b ? 1 : 0); }

int semverCompare(const SemVer &a, const SemVer &b) {
  int c = cmpU32(a.major, b.major);
  if (c) return c;
  c = cmpU32(a.minor, b.minor);
  if (c) return c;
  c = cmpU32(a.patch, b.patch);
  if (c) return c;
  const bool aPre = a.pre[0] != 0, bPre = b.pre[0] != 0;
  if (!aPre && !bPre) return 0;
  if (!aPre) return 1;    // a release is higher than any of its pre-releases
  if (!bPre) return -1;
  const char *pa = a.pre, *pb = b.pre;
  for (;;) {
    const char *ea = strchr(pa, '.');
    const char *eb = strchr(pb, '.');
    const size_t an = ea ? (size_t)(ea - pa) : strlen(pa);
    const size_t bn = eb ? (size_t)(eb - pb) : strlen(pb);
    c = compareIdentifier(pa, an, pb, bn);
    if (c) return c;
    if (!ea && !eb) return 0;
    if (!ea) return -1;   // fewer fields = lower when all earlier ones are equal
    if (!eb) return 1;
    pa = ea + 1;
    pb = eb + 1;
  }
}

bool semverIsNewer(const char *candidate, const char *current) {
  SemVer a, b;
  if (!semverParse(candidate, a) || !semverParse(current, b)) return false;
  return semverCompare(a, b) > 0;
}
