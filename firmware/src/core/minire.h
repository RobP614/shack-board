#pragma once
// Tiny regex for the `pattern` fields of webdev/schema.json, so the firmware checks values with the same patterns the
// setup page uses (and avoids std::regex's size and stack use on the ESP32). Compiled to a Thompson NFA (capped at 2048
// states) and simulated as a state set: stack use does not grow with the input length.
// Supported: ^ $ . literals \x escapes [a-z] [^...] (groups) | and the quantifiers ? * + {n} {n,} {n,m}.
// Semantics match JavaScript RegExp.test(): the pattern may match anywhere unless anchored.
#include <stddef.h>

// false if `pattern` uses unsupported syntax (a native test checks every schema pattern compiles).
bool minireValid(const char *pattern);
// true if `s` matches. An invalid pattern matches everything (logged by the caller's tests, never bricks a save).
bool minireMatch(const char *pattern, const char *s);
