"""Golden frames for `pio test -e native` -> test/gen/expected_frames.h, from tools/mockups/v2.py (the design source).
Adapted from the Bills Board gen_expected.py.

Run:  tools/.venv/bin/python firmware/tools/gen_expected.py     (needs Pillow: python3 -m venv tools/.venv &&
      tools/.venv/bin/pip install -r tools/requirements.txt)

Every frame comes from a v2.py screen function. Called with no arguments they draw the mockups in
assets/mockups/v2/raw/ (asserted below, so the PNGs and the goldens never drift); the variants pass other strings,
colors or data, the way the firmware's build functions would. EXPECTED_<screen><suffix>: suffix '' = page 1, _p2 =
page 2, _dim = the dim half of an alert pulse, as in v2.py.
"""
import os
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
RAW = os.path.join(ROOT, "assets", "mockups", "v2", "raw")
OUT = os.path.normpath(os.path.join(HERE, "..", "test", "gen", "expected_frames.h"))
sys.path.insert(0, os.path.join(ROOT, "tools", "mockups"))

import v2  # noqa: E402

AMB, GRN, WHT, GRY, RED, RED35 = v2.AMB, v2.GRN, v2.WHT, v2.GRY, v2.RED, v2.RED35
frames = {}


def add(name, pages, only=None):
    """Store every page of a v2 screen function's result as <name><suffix>."""
    for suf, cv, _ in pages:
        if only is None or suf in only:
            frames[name + suf] = cv.img.tobytes()


def one(name, cv):
    frames[name] = cv.img.tobytes()


# ---- the mockups (v2.py defaults); each must equal its PNG in assets/mockups/v2/raw ----
MOCKUPS = {"clock": v2.clock, "clock_big": v2.clock_big, "boot": v2.boot, "weather_now": v2.weather_now,
           "forecast": v2.forecast, "sun_moon": v2.sun_moon, "night_sky": v2.night_sky, "severe": v2.severe,
           "bands": v2.bands, "space": v2.space, "testcard": v2.testcard, "onair": v2.onair, "decodes": v2.decodes,
           "decodes_compact": v2.decodes_compact, "decode_call": v2.decode_call, "logged": v2.logged,
           "today": v2.today,
           "wifi_setup": v2.wifi_setup, "no_wifi": v2.no_wifi, "safe_mode": v2.safe_mode, "updating": v2.updating,
           "address": v2.address, "boot_hold": v2.boot_hold, "resetting": v2.resetting,
           # Phase 4
           "pota": v2.pota, "pota_watch": v2.pota_watch, "dx_spot": v2.dx_spot, "dx_watch": v2.dx_watch, "net": v2.net,
           "net_soon": v2.net_soon, "contest": v2.contest, "milestone": v2.milestone, "logbook": v2.logbook,
           # Phase 5
           "custom_text": v2.custom_text, "custom_scroll": v2.custom_scroll, "anniversary": v2.anniversary,
           "pinned": lambda: v2.pin_notice(True), "unpinned": lambda: v2.pin_notice(False),
           "power_reset": v2.power_reset, "wifi_failed": v2.wifi_failed}
for name, fn in MOCKUPS.items():
    pages = fn()
    for suf, cv, _ in pages:
        png = Image.open(os.path.join(RAW, f"{name}{suf}_raw.png")).convert("RGB")
        assert png.tobytes() == cv.img.tobytes(), f"v2.py {name}{suf} no longer matches {name}{suf}_raw.png (rerun v2.py)"
    add(name, pages)
night_rows = (("80-40", "GOOD"), ("30-20", "FAIR"), ("17-15", "POOR"), ("12-10", "POOR"))
add("bands_night", v2.bands(day=False, rows=night_rows))
for suf, cv, _ in v2.bands(day=False, rows=night_rows):
    png = Image.open(os.path.join(RAW, f"bands_night{suf}_raw.png")).convert("RGB")
    assert png.tobytes() == cv.img.tobytes(), "bands_night"

# ---- Phase 4 named variants in v2.py all_screens() (each has its PNG too) ----
PHASE4_NAMED = {
    "net_long": v2.net("HUDSON VALLEY NET", ("TODAY", "IN 45 MIN"), "147.255", "+", "PL 123.0"),
    "contest_live": v2.contest("ARRL DX SSB", "6 HR LEFT", True),
    "contest_long": v2.contest("WINTER FIELD DAY", "IN 30 HR"),
    "logbook_total": v2.logbook(cfm=None),
    "logbook_big": v2.logbook("12,345", v2.logbook_togo(7655, "20K"), None, 12345 / 20000),
}
for name, pages in PHASE4_NAMED.items():
    for suf, cv, _ in pages:
        png = Image.open(os.path.join(RAW, f"{name}{suf}_raw.png")).convert("RGB")
        assert png.tobytes() == cv.img.tobytes(), f"v2.py {name}{suf} no longer matches its PNG (rerun v2.py)"
    add(name, pages)

# ---- display.theme: every themed screen in green and white (v2.py themed_screens; amber = the mockups above) ----
for th in ("green", "white"):
    for name, pages in v2.themed_screens(v2.THEMES[th]):
        for suf, cv, _ in pages:
            png = Image.open(os.path.join(RAW, f"{name}_{th}{suf}_raw.png")).convert("RGB")
            assert png.tobytes() == cv.img.tobytes(), f"v2.py {name}_{th}{suf} no longer matches its PNG (rerun v2.py)"
        add(f"theme_{th}_{name}", pages)

# ---- Phase 4 variants: the fallbacks the firmware's build functions take (docs/LEGIBILITY.md "Phase 4 screens") ----
add("pota_watch_park", v2.pota_watch(watch='park'))
add("pota_watch_dx", v2.pota_watch("US-12345", "VE3/W2MXL", "VE3", "14.062", "SSB", 'park'))   # state drops for the star
add("pota_rtty", v2.pota("US-1234", "N1ABC", "NY", "28.074", "RTTY"), only={''})     # freq + mode: x 1..62, 3 px gap
add("pota_msk", v2.pota("US-1234", "N1ABC", "", "28.074", "MSK144"), only={''})     # MSK144 -> MSK, no state
add("pota_nomode", v2.pota("US-1234", "N1ABC", "NY", "7.074", ""), only={''})       # frequency centred
add("dx_long", v2.dx_spot("VP2V/W2MXL", "Tristan da Cunha & Gough Islands", "28.074", "FT8", v2.spot_age(59), "10M"))
add("dx_noband", v2.dx_spot("KH6/W9XYZ/QRP", "Sov Mil Order of Malta", "1.830", "OLIVIA", v2.spot_age(120), ""))
add("dx_watch_160", v2.dx_watch("KH6/W9XYZ/QRP", "Sov Mil Order of Malta", "1.830", "RTTY", v2.spot_age(0), "160M"))
add("net_24h_simplex", v2.net("ARES NET", ("TMRW", "20:00"), "3.920", "", ""))       # no tone: freq alone (y 17)
add("net_long_notone", v2.net("W2MXL SUNDAY NET", ("SUN", "ON NOW"), "1296.000", "+", ""))
add("net_soon_starting", v2.net_soon("HUDSON VALLEY NET", 0, "147.255", "+", "PL 123.0"))
add("contest_days_left", v2.contest("MY SPRINT 2027 X", v2.contest_when(12 * 24 * 60, True), True))
add("milestone_million", v2.milestone("1,000,000"), only={''})
add("today_heard_only", v2.today(qsos=None, heard="5", far="ON 20M"))
add("today_km", v2.today(qsos="1,234", last="VP2V/K9ABC", heard="256", far=v2.today_far(12430, "KM")))
add("logbook_small", v2.logbook("12", v2.logbook_togo(9988, "10K"), None, 12 / 10000))      # 2 px fill
add("logbook_million", v2.logbook("1,234,567", v2.logbook_togo(765433, "2M"), v2.logbook_cfm(1234567), 1234567 / 2000000))

# ---- custom text (Phase 5): & -> AND and characters B8 lacks left out; one px into a scroll; a line 1 px too wide ----
one("custom_amp", v2.custom_text("Q&A at 7:30 pm*")[0][1])
one("custom_scroll_1", v2.custom_text(v2.CUSTOM_LONG, 1)[0][1])
one("custom_scroll_7", v2.custom_text(v2.CUSTOM_LONG, 7)[0][1])
one("custom_63_end", v2.custom_text("73 DE W2MXL", 1)[0][1])

# ---- anniversary (Phase 5): 50 years, and 110 (the widest) ----
add("anniversary_50", v2.anniversary("50", "1979"))
add("anniversary_110", v2.anniversary("110", "1919"))

# ---- clock: settings and clock variants (2026-12-07 21:34 UTC = 4:34 PM EST) ----
one("clock_24h", v2.clock(local="16:34 EST")[0][1])
one("clock_local", v2.clock(big="4:34", label="PM", local="21:34 UTC")[0][1])
one("clock_local_24h", v2.clock(big="16:34", label="EST", local="21:34 UTC")[0][1])
one("clock_green", v2.clock(primary=GRN)[0][1])
one("clock_white", v2.clock(primary=WHT)[0][1])
one("clock_notime", v2.clock(big="--:--", local="--:-- EST")[0][1])
one("clock_summer", v2.clock(big="20:34", local="4:34 PM EDT")[0][1])        # 2026-07-01 20:34 UTC
one("clock_noon", v2.clock(big="16:34", local="12:34P EDT")[0][1])           # "12:34 PM EDT" is 63 px
one("clock_big_24h", v2.clock_big(local="16:34")[0][1])
one("clock_big_local", v2.clock_big(big="4:34", label="PM", local="21:34Z")[0][1])   # "21:34 UTC" too wide
one("clock_big_local_24h", v2.clock_big(big="16:34", label="EST", local="21:34Z")[0][1])
one("clock_big_notime", v2.clock_big(big="--:--", local="--:--")[0][1])
# the date page (2026-12-20): 2026-12-08 01:34 UTC = 8:34 PM EST on the 7th: the UTC date below; local big time;
# clock_big at 16:34 local 24 h
one("clock_date_utc", v2.clock_date(big="01:34", sub="DEC 8 UTC"))
one("clock_date_local", v2.clock_date(big="8:34", label="PM", sub="DEC 8 UTC"))
one("clock_date_big_24h", v2.clock_date(big="16:34", label="EST", sub="21:34 UTC"))
one("clock_date_sep", v2.clock_date(date="WED SEP 30", big="23:59", sub="7:59 PM EDT"))

# ---- boot: five calls (the window follows the lit one), green theme, a call too wide for 2x ----
calls5 = ["KN1AAA", "KA1BBB", "KB1CCC", "N1DDD", "K1ABC"]
one("boot5_0", v2.boot_stage(calls5, 0, GRN))
one("boot5_4", v2.boot_stage(calls5, 4, GRN))
one("boot5_end", v2.boot_end("K1ABC", "1975", GRN))
one("boot_end_long", v2.boot_end("VE3/W2MXL", "1969"))

# ---- weather_now: every icon, SI, 3-digit and negative temperatures, 100 % ----
for k in v2.ICON_KINDS:
    add("wx_" + k, v2.weather_now(kind=k), only={''})
add("weather_si", v2.weather_now(kind="snow", temp="-12", unit="C", wind="N 30 KPH", rh="HUMID 85%"))
add("weather_hot", v2.weather_now(kind="clear", temp="104", wind="WNW 112 MPH", rh="HUMID 100%"))
add("weather_cold", v2.weather_now(kind="clear_night", temp="-128", wind="WIND --", rh="HUMID --"))

# ---- weather_now with gusts and feels-like (2026-12-20): the real relay fixture, a gust too wide ----
add("weather_gust", v2.weather_now(kind="clear_night", temp="42", wind="WNW 8 G24", rh="FEELS 34"))
add("weather_feels_neg", v2.weather_now(kind="snow", temp="-2", unit="C", wind="N 30 G45", rh="FEELS -9"))

# ---- forecast (no chance of precipitation from the relay: one page) ----
add("forecast_kinds", v2.forecast(days=(("THU", "-5", "-12", "snow"), ("FRI", "70", "55", "thunder"),
                                        ("SAT", "61", "48", "partly")), pops=None))
add("forecast_two", v2.forecast(days=(("SUN", "50", "--", "fog"), ("MON", "52", "41", "drizzle")), pops=None))
add("forecast_wide", v2.forecast(days=(("MON", "104", "78", "clear"), ("TUE", "-12", "-20", "snow"),
                                       ("WED", "9", "-3", "cloudy")), pops=None))
# rain chance page: 100 %, a day without one, a snow day
add("forecast_pops", v2.forecast(days=(("THU", "-5", "-12", "snow"), ("FRI", "70", "55", "thunder"),
                                       ("SAT", "61", "48", "partly")), pops=("100%", "--", "5%")))

# ---- sun_moon: 24 h, moon phases ----
add("sun_moon_24h", v2.sun_moon(rise="07:15", set_="16:33", gray="15:50"), only={''})
add("sun_moon_now", v2.sun_moon(gray="NOW"), only={''})
for name, frac, wax, south, pct, word in (("new", 0.0, True, False, "0%", "NEW"), ("full", 1.0, True, False, "100%", "FULL"),
                                          ("waning", 0.5, False, False, "50%", "WANING"),
                                          ("south", 0.27, True, True, "27%", "WAXING")):
    add("moon_" + name, v2.sun_moon(frac=frac, waxing=wax, south=south, pct=pct, word=word), only={'_p2'})

# ---- night_sky ----
add("night_nogo", v2.night_sky(go=False, cloud="TOO CLOUDY", cloud_col=RED, dark="UNTIL 5:41A", moon="MOON 100%",
                               event="RISE 12:42A", aurora="NO AURORA"))
add("night_unknown", v2.night_sky(go=None, cloud="CLOUD --", cloud_col=GRY, dark="NO DARK", moon="MOON 0%",
                                  event="STAYS DOWN", aurora="AURORA --"))
add("night_avg", v2.night_sky(go=True, cloud="CLOUD 13%", cloud_col=GRN, dark="ALL NIGHT", moon="MOON 1%",
                              event="STAYS UP", aurora="AURORA LOW"), only={''})

# ---- severe ----
add("severe_amber", v2.severe(event="WIND CHILL ADVISORY", until=("UNTIL", "FURTHER", "NOTICE"), col=AMB))
add("severe_tstorm", v2.severe(event="SEVERE THUNDERSTORM WARNING", until=("FROM", "8:42 PM", "TODAY")),
    only={'', '_p2'})
add("severe_long", v2.severe(event="SMALL CRAFT ADVISORY FOR HAZARDOUS SEAS", col=AMB), only={''})

# ---- bands, space ----
add("bands_unknown", v2.bands(sfi="--", k="-", rows=(("80-40", "--"), ("30-20", "--"), ("17-15", "--"), ("12-10", "--"))))
add("space_red", v2.space(l1="KP 8.0", g="G4", l2="SEVERE", flare="FLARE X1.0", aurora="AURORA HI", col=RED,
                          barc=RED35, aurora_col=GRN))

# ---- WSJT-X: other bands and modes (MSK144 -> MSK: it does not fit beside the frequency), no band, long calls ----
add("onair_40m", v2.onair(freq="7.074", mode="FT4", band="40M"), only={'', '_p2'})
add("onair_msk", v2.onair(freq="50.260", mode="MSK", band="6M"), only={'', '_p2'})
add("onair_noband", v2.onair(freq="144.174", mode="FT8"), only={''})
add("decodes_two", v2.decodes(lines=(("K2DEF", "-04", 'cq'), ("W9XYZ", "+12", 'watch'))))
# PJ4/K1ABC: no room for the report; KH6/W9XYZ/P (68 px) -> its home call W9XYZ; 3D2/K1ABCD just fits after the pointer
add("decodes_long", v2.decodes(lines=(("PJ4/K1ABC", "-15", 'cq'), ("W9XYZ", "+02", 'watch'), ("3D2/K1ABCD", "-09", 'me'))))
add("decodes_compact_tx", v2.decodes_compact(head="FT4 40M", tx=True, lines=(
    ("CQ POTA KD9ABC", 'cq'), ("PJ4/K1ABC W9XYZ", 'other'), ("W2MXL N4ABC", 'me'), ("CQ NA W5ABC EM12", 'cq'))))
add("decode_call_long", v2.decode_call(call="VE3/K9ABC"))
add("logged_long", v2.logged(call="W9XYZ"))   # KH6/W9XYZ/P is 68 px even in B8
# ---- system screens ----
add("no_wifi_14", v2.no_wifi(down="DOWN 14 MIN"))
add("safe_mode_green", v2.safe_mode(call="VE3/W2MXL", primary=GRN))
for pct in (0, 1, 100):
    add(f"updating_{pct}", v2.updating(pct))
add("address_split", v2.address(host="SHACK-2", ip="192.168.100.200"))   # IP split at its second dot
add("boot_hold_1", v2.boot_hold(1))
add("boot_hold_4", v2.boot_hold(4))

lines = ["// GENERATED by firmware/tools/gen_expected.py from tools/mockups/v2.py -- do not edit.", "#pragma once",
         "#include <stdint.h>", ""]
for name, data in frames.items():
    lines.append(f"static const uint8_t EXPECTED_{name}[64 * 32 * 3] = {{")
    for i in range(0, len(data), 48):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 48]) + ",")
    lines.append("};")
    lines.append("")
open(OUT, "w").write("\n".join(lines))
print("wrote", OUT, len(frames), "frames")

# ---- Phase 4 text helpers: v2.py's answers for the firmware ports (test/gen/phase4_cases.h) ----
v2.phase4_fit_tests()   # the design's own checks first
OUT4 = os.path.normpath(os.path.join(HERE, "..", "test", "gen", "phase4_cases.h"))


def c(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


countries = list(v2.DX_TEST_NAMES) + [k.title() for k in v2.DX_SHORT] + ["Japan", "Uruguay", "Crete", "Brazil", ""]
calls = ["VP2V/W2MXL", "VK9/W2MXL/P", "3D2AG/P", "KH6/W9XYZ/QRP", "W1AW/5", "JA1XYZ", "VE3/W2MXL/MM", "K1ABC/AM"]
names = ["HUDSON VALLEY NE", "COUNTY ARES NET", "MORNINGCWTRAFFIC", "W2MXL SUNDAY NET", "WWWWWWWWWWWWWWWW",
         "HUDSON VALLEY NET", "WINTER FIELD DAY", "MY SPRINT 2027 X", "ares net", "A B C D E F G H I J K L", ""]
togo = [(158, "10K"), (7655, "20K"), (765433, "2M"), (1, "100K"), (99999, "100K"), (9988, "10K"), (842, "1.5K")]
cfm = [5544, 99999, 999999, 1234567, 0]
mins = [0, 1, 45, 59, 60, 61, 6 * 60 + 5, 30 * 60, 47 * 60 + 59, 48 * 60, 3 * 1440 + 600, 9 * 1440, 10 * 1440,
        12 * 1440, 30 * 1440, 99 * 1440]
ages = [0, 1, 3, 59, 60, 119, 120, 1439]
out = ["// GENERATED by firmware/tools/gen_expected.py from tools/mockups/v2.py -- do not edit.", "#pragma once", "",
       "struct StrCase { const char *in, *want; };", "struct RowsCase { const char *in; int n; const char *r0, *r1; };",
       "struct TogoCase { unsigned n; const char *target, *want; };", "struct CfmCase { unsigned n; const char *want; };",
       "struct WhenCase { long long minutes; bool live; const char *want; };",
       "struct AgeCase { int minutes; const char *want; };", ""]
out.append("static const StrCase COUNTRY_CASES[] = {")
out += [f"    {{{c(n)}, {c(v2.country_short(n))}}}," for n in countries]
out.append("};")
out.append("static const StrCase CALL_CASES[] = {")
out += [f"    {{{c(n)}, {c(v2.fit_call(n))}}}," for n in calls]
out.append("};")
out.append("static const RowsCase NAME_CASES[] = {")
for n in names:
    r = v2.name_rows(n)
    out.append(f"    {{{c(n)}, {len(r)}, {c(r[0])}, {c(r[1] if len(r) > 1 else '')}}},")
out.append("};")
out.append("static const TogoCase TOGO_CASES[] = {")
out += [f"    {{{n}u, {c(t)}, {c(v2.logbook_togo(n, t))}}}," for n, t in togo]
out.append("};")
out.append("static const CfmCase CFM_CASES[] = {")
out += [f"    {{{n}u, {c(v2.logbook_cfm(n))}}}," for n in cfm]
out.append("};")
out.append("static const WhenCase WHEN_CASES[] = {")
out += [f"    {{{m}, {'true' if live else 'false'}, {c(v2.contest_when(m, live))}}}," for m in mins for live in (False, True)]
out.append("};")
out.append("static const AgeCase AGE_CASES[] = {")
out += [f"    {{{m}, {c(v2.spot_age(m))}}}," for m in ages]
out.append("};")
out.append("")
open(OUT4, "w").write("\n".join(out))
print("wrote", OUT4, len(countries), "countries")
