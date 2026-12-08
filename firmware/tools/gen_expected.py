"""Golden frames for `pio test -e native` -> test/gen/expected_frames.h. Adapted from the Bills Board gen_expected.py.

Run:  tools/.venv/bin/python firmware/tools/gen_expected.py     (needs Pillow: python3 -m venv tools/.venv &&
      tools/.venv/bin/pip install -r tools/requirements.txt)

Sources:
  clock, boot_2        assets/mockups/raw/clock_raw.png, boot_raw.png (pixel-exact mockups)
  boot_0, boot_1       ham.py boot(stage) (its boot.gif stages; the raw GIF in assets is the 10x LED preview)
  clock_* variants     clock_v() below: ham.py clock() with its strings/colors as parameters. clock_v() with the
                       mockup inputs must reproduce clock_raw.png, which is asserted, so the variants share its layout.
  weather_now, forecast, night_sky, bands
                       assets/mockups/raw/*_raw.png (pixel-exact mockups); ham.py's functions take the screen's strings
                       as parameters whose defaults are the mockup inputs (asserted), and the variants below call them.
  sun_moon, severe, space
                       Phase 2 "design in style" screens: ham.py writes assets/mockups/raw/<name>_raw.png, which is the
                       reference here, so the Python stays the design source.
ham.py is loaded without running its side effects: only imports, plain assignments (colors, font overrides) and
function definitions are executed.
"""
import ast
import os
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
RAW = os.path.join(ROOT, "assets", "mockups", "raw")
MOCKUPS = os.path.join(ROOT, "tools", "mockups")
OUT = os.path.normpath(os.path.join(HERE, "..", "test", "gen", "expected_frames.h"))
sys.path.insert(0, MOCKUPS)


def has_call(node):
    return any(isinstance(n, ast.Call) for n in ast.walk(node))


def load_ham():
    tree = ast.parse(open(os.path.join(MOCKUPS, "ham.py")).read())
    keep = []
    for node in tree.body:
        if isinstance(node, (ast.Import, ast.ImportFrom, ast.FunctionDef)):
            keep.append(node)
        elif isinstance(node, ast.Assign) and not has_call(node.value):
            keep.append(node)
    ns = {"__name__": "ham_defs"}
    exec(compile(ast.Module(body=keep, type_ignores=[]), "ham.py", "exec"), ns)
    return ns


ham = load_ham()
Canvas, ctext, rtext, F5 = ham["Canvas"], ham["ctext"], ham["rtext"], ham["F5"]
AMB, GRN, WHT, GRY, TEAL, NAVY = (ham[k] for k in ("AMB", "GRN", "WHT", "GRY", "TEAL", "NAVY"))
RED, DGRY, NOGOBAR, AMB35, RED35 = (ham[k] for k in ("RED", "DGRY", "NOGOBAR", "AMB35", "RED35"))


def clock_v(call="W2MXL", big="21:34", left="UTC", right="4:34P EST", primary=AMB):
    """ham.py clock() with its inputs as parameters."""
    cv = Canvas(); cv.rect(0, 0, 63, 8, NAVY); ctext(cv, call, 1, primary, F5)
    ctext(cv, big, 10, WHT, F5, 2)
    cv.text(left, 1, 26, TEAL); rtext(cv, right, 62, 26, GRY); return cv


def png(name):
    img = Image.open(os.path.join(RAW, name + ".png")).convert("RGB")
    assert img.size == (64, 32), name
    return img.tobytes()


frames = {
    "clock": png("clock_raw"),
    "boot_2": png("boot_raw"),
    "boot_0": ham["boot"](0).img.tobytes(),
    "boot_1": ham["boot"](1).img.tobytes(),
    # 2026-12-07 21:34 UTC = 16:34 EST
    "clock_24h": clock_v(right="16:34 EST").img.tobytes(),
    "clock_local": clock_v(big="4:34", left="EST PM", right="21:34 UTC").img.tobytes(),
    "clock_local_24h": clock_v(big="16:34", left="EST", right="21:34 UTC").img.tobytes(),
    "clock_green": clock_v(primary=GRN).img.tobytes(),
    "clock_white": clock_v(primary=WHT).img.tobytes(),
    "clock_notime": clock_v(big="--:--", right="--:-- EST").img.tobytes(),
    "clock_summer": clock_v(big="20:34", right="4:34P EDT").img.tobytes(),   # 2026-07-01 20:34 UTC
}
for name in ("weather_now", "forecast", "night_sky", "bands", "sun_moon", "severe", "space"):
    frames[name] = png(name + "_raw")
    assert ham[name]().img.tobytes() == frames[name], "ham.py %s() no longer matches %s_raw.png" % (name, name)
wn, fc, ns, sm, sv, sp, bd = (ham[k] for k in ("weather_now", "forecast", "night_sky", "sun_moon", "severe", "space", "bands"))
for k in ham["WX_KINDS"]:
    frames["wx_" + k] = wn(icon=k).img.tobytes()
frames.update({
    # full-path cases (test_screens builds these from relay JSON + settings + clock)
    "weather_si": wn(icon="snow", temp="-12", unit="C", time="19:42", wind="N 30", rh="RH 85").img.tobytes(),
    "forecast_kinds": fc(days=(("THU", "-5", "-12", "snow"), ("FRI", "70", "55", "thunder"),
                               ("SAT", "61", "48", "partly"))).img.tobytes(),
    "forecast_two": fc(days=(("SUN", "50", "--", "fog"), ("MON", "52", "41", "drizzle"))).img.tobytes(),
    "night_nogo": ns(cloud="CLOUD 65%", cloud_col=RED, dark="DARK TIL 5:41A", aurora="AURORA UNLIKELY", moon=4,
                     go="IMAGING: NO GO", bar=NOGOBAR).img.tobytes(),
    "night_unknown": ns(cloud="CLOUD --", cloud_col=GRY, dark="NO FULL DARK", aurora="AURORA --", moon=0,
                        go="NO CLOUD DATA", bar=DGRY).img.tobytes(),
    "sun_moon_24h": sm(rise="07:15", set_="16:33", gray="15:50-17:04").img.tobytes(),
    "severe_amber_off": sv(event="WIND CHILL ADVISORY", until="IN EFFECT NOW", col=AMB, bar=AMB35, on=False,
                           header="ALERT 2 OF 2").img.tobytes(),
    "severe_off": sv(on=False).img.tobytes(),
    "space_red": sp(kp="KP 8.0", g="G4", g_col=RED, storm="SEVERE STORM", storm_col=RED, flare="FLARE X1.0", r="R3",
                    r_col=RED, aurora="AURORA HIGH", aurora_col=GRN, bar=RED35).img.tobytes(),
    "space_off": sp(on=False).img.tobytes(),
    "bands_unknown": bd(sfi="--", k="-", rows=(("80-40", "", ""), ("30-20", "", ""), ("17-15", "", ""),
                                                ("12-10", "", ""))).img.tobytes(),
})
for i in range(8):
    frames["moon_%d" % i] = ns(moon=i).img.tobytes()
    frames["moon_%d_s" % i] = ns(moon=i, south=True).img.tobytes()
assert ham["clock"]().img.tobytes() == frames["clock"], "ham.py clock() no longer matches clock_raw.png"
assert clock_v().img.tobytes() == frames["clock"], "clock_v() drifted from ham.py clock()"
assert ham["boot"](2).img.tobytes() == frames["boot_2"], "ham.py boot(2) no longer matches boot_raw.png"

lines = ["// GENERATED by firmware/tools/gen_expected.py from assets/mockups/raw/*.png and tools/mockups/ham.py"
         " -- do not edit.", "#pragma once", "#include <stdint.h>", ""]
for name, data in frames.items():
    lines.append(f"static const uint8_t EXPECTED_{name}[64 * 32 * 3] = {{")
    for i in range(0, len(data), 48):
        lines.append("  " + ",".join(str(b) for b in data[i:i + 48]) + ",")
    lines.append("};")
    lines.append("")
open(OUT, "w").write("\n".join(lines))
print("wrote", OUT, len(frames), "frames")
