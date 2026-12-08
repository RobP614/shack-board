#pragma once
// Ported from the Bills Board unchanged.
// Semantic Versioning 2.0 parsing and precedence (portable, no heap). Used to decide whether an OTA
// manifest is newer than the running firmware: 0.2.0-beta.1 < 0.2.0-beta.2 < 0.2.0.
#include <stdint.h>

struct SemVer {
  uint32_t major = 0, minor = 0, patch = 0;
  char pre[48] = "";   // pre-release without the leading '-' ("beta.1"), "" = a normal release
};

// Parses "MAJOR.MINOR.PATCH[-prerelease][+build]". Strict: no leading 'v', no leading zeros in numeric
// parts, identifiers are [0-9A-Za-z-]+ and non-empty, pre-release at most 47 chars. Build metadata is
// validated and ignored (it never affects precedence). Returns false (out untouched) if invalid.
bool semverParse(const char *s, SemVer &out);

// Precedence per SemVer 2.0 section 11: <0, 0, >0.
int semverCompare(const SemVer &a, const SemVer &b);

// true only if both strings are valid and `candidate` has higher precedence than `current`.
bool semverIsNewer(const char *candidate, const char *current);
