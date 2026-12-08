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
           "bands": v2.bands, "space": v2.space, "testcard": v2.testcard}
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

# ---- forecast ----
add("forecast_kinds", v2.forecast(days=(("THU", "-5", "-12", "snow"), ("FRI", "70", "55", "thunder"),
                                        ("SAT", "61", "48", "partly"))))
add("forecast_two", v2.forecast(days=(("SUN", "50", "--", "fog"), ("MON", "52", "41", "drizzle"))))
add("forecast_wide", v2.forecast(days=(("MON", "104", "78", "clear"), ("TUE", "-12", "-20", "snow"),
                                       ("WED", "9", "-3", "cloudy"))))

# ---- sun_moon: 24 h, moon phases ----
add("sun_moon_24h", v2.sun_moon(rise="07:15", set_="16:33", gray="15:50"), only={''})
add("sun_moon_now", v2.sun_moon(gray="NOW"), only={''})
for name, frac, wax, south, pct, word in (("new", 0.0, True, False, "0%", "NEW"), ("full", 1.0, True, False, "100%", "FULL"),
                                          ("waning", 0.5, False, False, "50%", "WANING"),
                                          ("south", 0.27, True, True, "27%", "WAXING")):
    add("moon_" + name, v2.sun_moon(frac=frac, waxing=wax, south=south, pct=pct, word=word), only={'_p2'})

# ---- night_sky ----
add("night_nogo", v2.night_sky(go=False, cloud="CLOUD 65%", cloud_col=RED, dark="UNTIL 5:41A", moon="MOON 100%",
                               aurora="NO AURORA"))
add("night_unknown", v2.night_sky(go=None, cloud="CLOUD --", cloud_col=GRY, dark="NO DARK", moon="MOON 0%",
                                  aurora="AURORA --"))

# ---- severe ----
add("severe_amber", v2.severe(event="WIND CHILL ADVISORY", until=("UNTIL", "FURTHER", "NOTICE"), col=AMB))
add("severe_tstorm", v2.severe(event="SEVERE THUNDERSTORM WARNING", until=("FROM", "8:42 PM", "TODAY")),
    only={'', '_p2'})
add("severe_long", v2.severe(event="SMALL CRAFT ADVISORY FOR HAZARDOUS SEAS", col=AMB), only={''})

# ---- bands, space ----
add("bands_unknown", v2.bands(sfi="--", k="-", rows=(("80-40", "--"), ("30-20", "--"), ("17-15", "--"), ("12-10", "--"))))
add("space_red", v2.space(l1="KP 8.0", g="G4", l2="SEVERE", flare="FLARE X1.0", aurora="AURORA HI", col=RED,
                          barc=RED35, aurora_col=GRN))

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
