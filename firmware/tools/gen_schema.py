"""Generate src/core/schema_gen.h/.cpp from firmware/webdev/schema.json (the single source of the settings schema,
ARCHITECTURE section 4). Stdlib only. Runs before every PlatformIO build (tools/gen_schema_pre.py) and from the
simulator Makefile; writes only when the output changes.

Output:
  SCHEMA_JSON      the schema.json payload, minified: GET /api/schema serves it verbatim
  SCHEMA_KEYS[]    one row per section.key (types, defaults, limits, enums) for core/settings.cpp validation
  SCREEN_KEYS[]    the per-entry rules of the "screens" section (enabled, dwell)
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.normpath(os.path.join(HERE, "..", "webdev", "schema.json"))
OUT = os.path.normpath(os.path.join(HERE, "..", "src", "core"))

TYPES = {"string": "String", "bool": "Bool", "int": "Int", "enum": "Enum", "date": "Date", "time": "Time",
         "calls": "Calls", "strings": "Strings", "secret": "Secret", "multi": "Multi", "table": "Table",
         "utcdatetime": "UtcDateTime"}
COLUMN_TYPES = {"string", "bool", "int", "enum", "date", "time", "utcdatetime"}
VALIDATION_FIELDS = {"type", "default", "min", "max", "minLen", "maxLen", "pattern", "upper", "lower", "enum",
                     "maxItems", "itemMaxLen", "cap", "maxKey", "columns", "afterKey"}
UI_FIELDS = {"label", "help", "slider", "placeholder", "lowLabel", "highLabel", "addLabel", "charset", "hidden", "soon",
             "itemLabel"}
REGEX_CHARS = set("^$[]()?*+{}|.\\-,") | set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/_ ")


def cstr(s):
    if s is None:
        return "nullptr"
    out = ['"']
    for ch in s:
        o = ord(ch)
        if ch in '"\\':
            out.append("\\" + ch)
        elif 32 <= o < 127:
            out.append(ch)
        else:   # UTF-8 bytes as octal escapes (safe next to any following char)
            out.extend("\\%03o" % b for b in ch.encode("utf-8"))
    out.append('"')
    return "".join(out)


def check_default(path, d):
    t, v = d["type"], d.get("default")
    ok = {"string": isinstance(v, str), "secret": isinstance(v, str), "date": isinstance(v, str),
          "time": isinstance(v, str), "bool": isinstance(v, bool),
          "int": isinstance(v, int) and not isinstance(v, bool),
          "enum": isinstance(v, str) and v in [e["v"] for e in d.get("enum", [])],
          "calls": isinstance(v, list) and all(isinstance(x, str) for x in v),
          "strings": isinstance(v, list) and all(isinstance(x, str) for x in v),
          "utcdatetime": isinstance(v, str),
          "multi": isinstance(v, list) and all(x in [e["v"] for e in d.get("enum", [])] for x in v),
          "table": isinstance(v, list) and all(isinstance(x, dict) for x in v)}[t]
    if not ok:
        raise SystemExit(f"gen_schema: {path}: default {v!r} does not fit type {t}")


def row(section, key, d, col_first=0, col_count=0, in_table=False):
    path = f"{section}.{key}"
    if d.get("type") not in TYPES:
        raise SystemExit(f"gen_schema: {path}: unknown type {d.get('type')!r} (known: {', '.join(TYPES)})")
    for f in d:
        if f not in VALIDATION_FIELDS | UI_FIELDS:
            print(f"gen_schema: warning: {path}: field {f!r} is not used by the firmware", file=sys.stderr)
    check_default(path, d)
    pat = d.get("pattern")
    if pat is not None and not set(pat) <= REGEX_CHARS:
        raise SystemExit(f"gen_schema: {path}: pattern {pat!r} uses syntax core/minire.cpp does not support")
    enum_ident = "nullptr"
    enum_count = 0
    decl = ""
    if d["type"] in ("enum", "multi"):
        vals = [e["v"] for e in d["enum"]]
        enum_ident = f"ENUM_{section}_{key}"
        enum_count = len(vals)
        decl = f"static const char *const {enum_ident}[] = {{" + ", ".join(cstr(v) for v in vals) + "};"
    mk = d.get("maxKey")
    if mk is not None and not in_table and mk not in SCHEMA[section]:
        raise SystemExit(f"gen_schema: {path}: maxKey {mk!r} is not a key of {section}")

    def num(name, dflt="0"):
        return str(int(d[name])) if name in d else dflt

    fields = [
        cstr(section), cstr(key), cstr(d.get("label", key)), f"SType::{TYPES[d['type']]}",
        cstr(json.dumps(d.get("default"), separators=(",", ":"))),
        "true" if "min" in d else "false", num("min"), "true" if "max" in d else "false", num("max"),
        num("minLen", "-1"), num("maxLen", "-1"), cstr(pat),
        "true" if d.get("upper") else "false", "true" if d.get("lower") else "false",
        enum_ident, str(enum_count), num("maxItems", "-1"), num("itemMaxLen", "-1"), num("cap", "-1"), cstr(mk),
        str(col_first), str(col_count), cstr(d.get("afterKey")),
    ]
    return decl, "  {" + ", ".join(fields) + "},"


def write_if_changed(path, text):
    if os.path.exists(path) and open(path).read() == text:
        return False
    open(path, "w").write(text)
    return True


def main():
    global SCHEMA
    SCHEMA = json.load(open(SRC))
    if "screens" not in SCHEMA:
        raise SystemExit("gen_schema: schema.json has no 'screens' section (enabled/dwell rules)")
    decls, keys, screen_keys, col_keys = [], [], [], []
    for section, entries in SCHEMA.items():
        for key, d in entries.items():
            first, count = len(col_keys), 0
            if d.get("type") == "table":
                cols = d.get("columns")
                if not cols:
                    raise SystemExit(f"gen_schema: {section}.{key}: a table needs columns")
                for ck, cd in cols.items():
                    if cd.get("type") not in COLUMN_TYPES:
                        raise SystemExit(f"gen_schema: {section}.{key}.{ck}: column type must be one of {sorted(COLUMN_TYPES)}")
                    ak = cd.get("afterKey")
                    if ak is not None and ak not in cols:
                        raise SystemExit(f"gen_schema: {section}.{key}.{ck}: afterKey {ak!r} is not a column")
                    cdecl, cr = row(f"{section}.{key}", ck, cd, in_table=True)
                    if cdecl:
                        decls.append(cdecl.replace(f"ENUM_{section}.{key}_", f"ENUM_{section}_{key}_"))
                    col_keys.append(cr.replace(f"ENUM_{section}.{key}_", f"ENUM_{section}_{key}_"))
                    count += 1
            decl, r = row(section, key, d, first, count)
            if decl:
                decls.append(decl)
            (screen_keys if section == "screens" else keys).append(r)
    h = """// GENERATED by firmware/tools/gen_schema.py from firmware/webdev/schema.json -- do not edit.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Multi = several of the enum values (array of strings); Table = array of objects with the columns listed in
// COLUMN_KEYS[colFirst .. colFirst+colCount); UtcDateTime = "2026-12-19T14:00Z".
enum class SType : uint8_t { String, Bool, Int, Enum, Date, Time, Calls, Strings, Secret, Multi, Table, UtcDateTime };

// One settings key. Lengths and counts are -1 when the schema does not set them.
struct SchemaKey {
  const char *section;
  const char *key;
  const char *label;
  SType type;
  const char *defaultJson;   // JSON literal
  bool hasMin;
  int32_t min;
  bool hasMax;
  int32_t max;
  int16_t minLen;
  int16_t maxLen;
  const char *pattern;       // regex (core/minire), nullptr = none
  bool upper;                // value is upper-cased before validation
  bool lower;                // value is lower-cased before validation
  const char *const *enumValues;
  uint8_t enumCount;
  int16_t maxItems;
  int16_t itemMaxLen;
  int32_t cap;               // > 0: values above it are clamped silently (brightness)
  const char *maxKey;        // key in the same section this value may not exceed, nullptr = none
  int16_t colFirst;          // Table: first column in COLUMN_KEYS
  int16_t colCount;          // Table: number of columns
  const char *afterKey;      // table column (UtcDateTime): must be later than this column of the same row
};

extern const SchemaKey SCHEMA_KEYS[];
extern const size_t SCHEMA_KEY_COUNT;
extern const SchemaKey COLUMN_KEYS[];   // table columns (section "section.key", key = column name)
extern const size_t COLUMN_KEY_COUNT;
extern const SchemaKey SCREEN_KEYS[];   // rules for every screens[] entry (section "screens")
extern const size_t SCREEN_KEY_COUNT;
extern const char SCHEMA_JSON[];        // GET /api/schema payload
"""
    c = ["// GENERATED by firmware/tools/gen_schema.py from firmware/webdev/schema.json -- do not edit.",
         '#include "schema_gen.h"', ""]
    c += decls + [""]
    c += ["const SchemaKey SCHEMA_KEYS[] = {"] + keys + ["};",
          "const size_t SCHEMA_KEY_COUNT = sizeof(SCHEMA_KEYS) / sizeof(SCHEMA_KEYS[0]);", ""]
    c += ["const SchemaKey COLUMN_KEYS[] = {"] + (col_keys or ["  {}"]) + ["};",
          "const size_t COLUMN_KEY_COUNT = %d;" % len(col_keys), ""]
    c += ["const SchemaKey SCREEN_KEYS[] = {"] + screen_keys + ["};",
          "const size_t SCREEN_KEY_COUNT = sizeof(SCREEN_KEYS) / sizeof(SCREEN_KEYS[0]);", ""]
    payload = json.dumps(SCHEMA, separators=(",", ":"), ensure_ascii=False)
    c.append("const char SCHEMA_JSON[] =")
    for i in range(0, len(payload), 100):
        c.append("  " + cstr(payload[i:i + 100]))
    c[-1] += ";"
    c.append("")
    changed = write_if_changed(os.path.join(OUT, "schema_gen.h"), h)
    changed |= write_if_changed(os.path.join(OUT, "schema_gen.cpp"), "\n".join(c))
    print("gen_schema: %s (%d keys, %d screen keys)" % ("updated src/core/schema_gen.*" if changed else "up to date",
                                                       len(keys), len(screen_keys)))


if __name__ == "__main__":
    main()
