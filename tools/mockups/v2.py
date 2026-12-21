"""v2 mockups: every screen redrawn under docs/LEGIBILITY.md (bold B8 / B12 / B16, pictogram icons, paging).

    tools/.venv/bin/python tools/mockups/v2.py

writes
    assets/mockups/v2/raw/<screen>[_p2]_raw.png   true 64x32 frames (1 px = 1 LED), one per page
    assets/mockups/v2/raw/<screen>.gif            pages / flash states in sequence
    assets/mockups/v2/led/<screen>[_p2].png       10x LED-dot previews, plus <screen>.gif
    assets/mockups/v2/compare/<screen>.png        old vs new, sharp and "squint" (defocus) rows
    assets/mockups/v2/compare/overall.png         every screen, old | new
    assets/mockups/v2/compare/phase4.png          the Phase 4 screens (DX, POTA watch, net, contest, milestone, logbook)
    assets/mockups/v2/compare/themes.png          the themed screens in amber, green and white, day and night level
    assets/mockups/v2/led/icons.png               the weather pictograms and moon phases
    assets/mockups/led/font_sheet.png             every glyph of F3, F5, S5, B8, B12, B16
and then runs the bold check (check_bold.py) over v2/raw. This file is the design source for the firmware:
firmware/tools/gen_fonts.py, gen_icons.py and gen_expected.py import it (fonts, ICONS, and the screen functions,
whose parameters are the strings a screen shows, so the golden variants share the mockup layout). ham.py,
assets/mockups/raw and assets/mockups/led are v1 history and are not touched.
"""
import math, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from PIL import Image, ImageDraw, ImageFilter, ImageFont
from fonts import F3, F5, S5, B8, B12, B16
import check_bold

W, H, CELL = 64, 32, 10
ASSETS = os.path.normpath(os.path.join(HERE, "..", "..", "assets", "mockups"))
V2 = os.path.join(ASSETS, "v2")

# ---- palette (SPEC section 5, LED-tuned). Text colors are all >= 140 on their brightest channel. ----
BLK = (0, 0, 0)
AMB = (255, 150, 0); GRN = (0, 210, 70); RED = (235, 20, 35); YEL = (255, 205, 0); WHT = (230, 230, 230)
GRY = (140, 140, 140); DGRY = (40, 40, 40); TEAL = (0, 170, 200); MAG = (220, 60, 220); MOON = (230, 230, 200)
NAVY = (10, 30, 90)                      # header bar, already about 35 %
def pct35(c): return tuple(int(v * 0.35) for v in c)
RED35, AMB35, GRN35, YEL35 = pct35(RED), pct35(AMB), pct35(GRN), pct35(YEL)

# ---- the two layout grids ----
ROW = (1, 12, 23)        # text grid: three B8 rows; a header bar (y0-9) may sit behind row 0
VAL_Y, SUB_Y = 11, 24    # value grid: header bar y0-9, B12 value y11-22, B8 line y24-31


class Canvas:
    def __init__(self, w=W, h=H, bg=BLK):
        self.w, self.h = w, h
        self.img = Image.new("RGB", (w, h), bg)
        self.px = self.img.load()

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[x, y] = c

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, c)

    def text(self, s, x, y, c, font=B8, scale=1, spacing=1):
        for ch in s.upper():
            g = font.get(ch, font[' '])
            for gy, row in enumerate(g):
                for gx, b in enumerate(row):
                    if b == '#':
                        self.rect(x + gx * scale, y + gy * scale, x + gx * scale + scale - 1, y + gy * scale + scale - 1, c)
            x += len(g[0]) * scale + spacing
        return x


def tw(s, font=B8, scale=1, spacing=1):
    return sum(len(font.get(ch, font[' '])[0]) * scale + spacing for ch in s.upper()) - spacing

def ctext(cv, s, y, c, font=B8, cx=W // 2, scale=1, spacing=1):
    cv.text(s, cx - tw(s, font, scale, spacing) // 2, y, c, font, scale, spacing)

def rtext(cv, s, x_right, y, c, font=B8):
    cv.text(s, x_right - tw(s, font) + 1, y, c, font)

def bar(cv, c=NAVY):
    cv.rect(0, 0, W - 1, 9, c)

def spread(cv, parts, y, x0=1, x1=62):
    """Lay text parts (string, color) left to right with equal gaps, first at x0, last ending at x1."""
    ws = [tw(s) for s, _ in parts]
    gap = (x1 - x0 + 1 - sum(ws)) / max(1, len(parts) - 1)
    x = x0
    for (s, c), w in zip(parts, ws):
        cv.text(s, int(round(x)), y, c)
        x += w + gap


# ---------------------------------------------------------------------------------------------- icons
# 14x10 pictograms, every lit shape >= 2 px. Y sun, W cloud, G grey cloud, T rain, M moon.
ICOL = {'Y': YEL, 'W': WHT, 'G': GRY, 'T': TEAL, 'M': MOON}
_CLOUD6 = [".......CCCC...",
           "...CC.CCCCCC..",
           "..CCCCCCCCCCC.",
           ".CCCCCCCCCCCCC",
           "CCCCCCCCCCCCCC",
           ".CCCCCCCCCCCC."]
def _cl(c): return [r.replace('C', c) for r in _CLOUD6]
ICONS = {
 'clear': ["......YY......",
           "..YY..YY..YY..",
           "..YY......YY..",
           ".....YYYY.....",
           "YY..YYYYYY..YY",
           "YY..YYYYYY..YY",
           ".....YYYY.....",
           "..YY......YY..",
           "..YY..YY..YY..",
           "......YY......"],
 'partly': [".....YY.......",
            ".YY..YY..YY...",
            ".YY......YY...",
            "....YYYY......",
            "YY.YYYYYY.....",
            "YY.YYYYY.WWWW.",
            "....WW.WWWWWW.",
            "...WWWWWWWWWWW",
            "..WWWWWWWWWWWW",
            "...WWWWWWWWWW."],
 'cloudy': ["..............", ".............."] + _cl('W') + ["..............", ".............."],
 'fog': ["..............",
         "..GGGGGGGGGG..",
         "..GGGGGGGGGG..",
         "..............",
         "GGGGGGGGGGGG..",
         "GGGGGGGGGGGG..",
         "..............",
         "..GGGGGGGGGGGG",
         "..GGGGGGGGGGGG",
         ".............."],
 'drizzle': _cl('G') + ["..............",
                        "..TT....TT....",
                        "..TT....TT....",
                        ".............."],
 'rain': _cl('G') + ["..............",
                     "..TT..TT..TT..",
                     ".TT..TT..TT...",
                     "TT..TT..TT...."],
 'snow': _cl('G') + ["..............",
                     ".WW.....WW....",
                     ".WW..WW.WW....",
                     ".....WW......."],
 'thunder': _cl('G')[:5] + [".GGGGG.YYY.GG.",
                            "......YYY.....",
                            ".....YYYYYY...",
                            "........YYY...",
                            ".......YY....."],
 'clear_night': [".....MMMM.....",
                 "...MMMM.......",
                 "..MMMM........",
                 "..MMM.........",
                 "..MMM.........",
                 "..MMM.........",
                 "..MMMM........",
                 "...MMMM...MM..",
                 "....MMMMMMM...",
                 "......MMMM...."],
 'partly_night': ["...MMM........",
                  ".MMMM.........",
                  ".MMM..........",
                  ".MMM..........",
                  ".MMMM....MM...",
                  "..MMMMMM.WWWW.",
                  "....WW.WWWWWW.",
                  "...WWWWWWWWWWW",
                  "..WWWWWWWWWWWW",
                  "...WWWWWWWWWW."],
}
ICON_KINDS = ['clear', 'partly', 'cloudy', 'fog', 'drizzle', 'rain', 'snow', 'thunder', 'clear_night', 'partly_night']

def icon(cv, kind, x, y, scale=1):
    for gy, row in enumerate(ICONS[kind]):
        for gx, ch in enumerate(row):
            if ch != '.':
                cv.rect(x + gx * scale, y + gy * scale, x + gx * scale + scale - 1, y + gy * scale + scale - 1, ICOL[ch])

def moon_disc(cv, x, y, frac, waxing=True, d=14, south=False):
    """Moon, d x d, top-left (x, y). frac = illuminated fraction 0..1. The unlit part is drawn dark grey so the
    disc always reads as a moon (never a lone sliver)."""
    r = d / 2
    k = 1 - 2 * frac
    right = waxing != south
    for j in range(d):
        yy = j + 0.5 - r
        hw = math.sqrt(max(0.0, r * r - yy * yy))
        for i in range(d):
            xx = i + 0.5 - r
            if abs(xx) > hw + 0.15:
                continue
            edge = min(k * hw, hw - 2)                   # a crescent is never thinner than 2 px
            lit = 0.03 < frac and (frac > 0.97 or (xx if right else -xx) > edge)
            cv.set(x + i, y + j, MOON if lit else DGRY)

def arrow(cv, x, y, up, c):
    """8x8 block arrow (sunrise / sunset marker)."""
    rows = ["...##...", "..####..", ".######.", "########", "...##...", "...##...", "...##...", "...##..."]
    if not up: rows = rows[::-1]
    for gy, row in enumerate(rows):
        for gx, ch in enumerate(row):
            if ch == '#': cv.set(x + gx, y + gy, c)


# -------------------------------------------------------------------------------------------- screens
# Each function returns a list of pages: (suffix, canvas, ms). Page 1 has suffix ''.
def clock_page(head, big, label, local, head_col):
    cv = Canvas(); bar(cv); ctext(cv, head, ROW[0], head_col)
    w = tw(big, B12) + 3 + tw(label); x = (W - w) // 2
    x = cv.text(big, x, VAL_Y, WHT, B12) + 2
    cv.text(label, x, VAL_Y + 4, TEAL)
    ctext(cv, local, SUB_Y, GRY)
    return cv

def clock_date(date="MON DEC 7", big="21:34", label="UTC", sub="4:34 PM EST"):
    """Page 2 of both clock styles (2026-12-20): the local date on the bar in white where page 1 has the call, the
    time and label as on clock(), and below them the UTC date when it is not the local date ("DEC 8 UTC"), else the
    same line as clock() page 1. Both dates fit B8 in 62 px ("WED SEP 30" is 55 px, "SEP 30 UTC" 54 px)."""
    return clock_page(date, big, label, sub, WHT)

def clock(call="W2MXL", big="21:34", label="UTC", local="4:34 PM EST", primary=AMB, date="MON DEC 7", sub2=None):
    """Page 1: the call on the bar (theme color), the big time in B12 + label (teal), a grey line below.
    Page 2: clock_date(); sub2 = its bottom line (default: the same as page 1)."""
    return [('', clock_page(call, big, label, local, primary), 10000),
            ('_p2', clock_date(date, big, label, sub2 or local), 10000)]

def clock_big(big="21:34", label="UTC", local="4:34P", date="MON DEC 7", date_label=None, date_sub="4:34 PM EST"):
    """Option: the time as large as the panel allows (B16). Costs the callsign header. Page 2 is the same date page
    as clock() (B12 time), with that style's label and bottom line."""
    cv = Canvas(); ctext(cv, big, 2, WHT, B16, spacing=2)
    cv.text(label, 2, 23, TEAL); rtext(cv, local, 61, 23, GRY)
    return [('', cv, 10000), ('_p2', clock_date(date, big, date_label or label, date_sub), 10000)]

def boot_stage(calls, stage, primary=AMB):
    """Stage `stage`: the calls one per text row, the lit one in the theme color, earlier ones grey, later ones dark.
    More than three calls: the three-row window follows the lit call."""
    cv = Canvas(); n = len(calls); start = max(0, min(stage - 2, n - 3))
    for row in range(3):
        i = start + row
        if i >= n: break
        ctext(cv, calls[i], ROW[row], primary if i == stage else GRY if i < stage else DGRY)
    return cv

def boot_end(call="W2MXL", year="1969", primary=AMB):
    """The current call at 2x (B8 at 1x when 2x does not fit in 62 px) over SINCE <year>."""
    cv = Canvas()
    if tw(call, B8, 2) <= 62: ctext(cv, call, 2, primary, B8, scale=2)
    else: ctext(cv, call, 6, primary)
    ctext(cv, "SINCE " + year, 22, WHT)
    return cv

def boot(calls=("WN2MXL", "WA2MXL", "W2MXL"), year="1969", primary=AMB):
    n = len(calls)
    pages = [('' if st == n - 1 else f'_f{st}', boot_stage(calls, st, primary), 900) for st in range(n)]
    pages.append(('_end', boot_end(calls[-1], year, primary), 2500))
    return [pages[n - 1]] + pages[:n - 1] + [pages[n]]   # page '' first for the stills; gif order fixed below

def weather_now(kind='rain', temp='34', unit='F', wind='WNW 12 G20', rh='FEELS 27'):
    """Temperature in B16 when it fits 23 px (two digits), else B12 (three digits, minus sign); the degree + unit
    are dropped when the number and unit together would be wider than the 34 px right of the icon.
    wind (page 1): "WNW 12 G20" when the gusts are at least 5 above the wind (the unit drops), else "WNW 12 MPH".
    rh (page 2): "FEELS 27" when the feels-like temperature is 3 or more from the temperature, else "HUMID 71%"."""
    pages = []
    for suf, line, col in (('', wind, WHT), ('_p2', rh, WHT)):
        cv = Canvas(); icon(cv, kind, 1, 1, 2)
        font = B16 if tw(temp, B16, spacing=2) <= 23 else B12
        sp = 2 if font is B16 else 1
        wt = tw(temp, font, spacing=sp) + 2 + 2 + 1 + 5
        with_unit = wt <= 34
        if not with_unit: wt = tw(temp, font, spacing=sp)
        x = 30 + (34 - wt) // 2
        x = cv.text(temp, x, 2, WHT, font, spacing=sp)
        if with_unit: cv.text("*" + unit, x, 2, GRY)
        ctext(cv, line, 23, col)
        pages.append((suf, cv, 4000))
    return pages

FC_ICON_X, FC_HI_R, FC_LO_R = 22, 48, 62
def forecast(days=(("MON", "38", "27", 'clear'), ("TUE", "33", "22", 'cloudy'), ("WED", "41", "30", 'rain')),
             pops=("0%", "10%", "80%")):
    """One row per day: day (grey), icon, high (white, right edge x48), low (teal, right edge x62). A high wider than
    12 px ("-12", "100") would touch the icon: that row drops its icon (the temperatures matter more).
    Page 2 (when the relay sent any chance of precipitation): the same days, the rain icon (snow on a snow day) and
    the chance of precipitation (white, right edge x62; "--" for a day without one). pops None: one page."""
    cv = Canvas()
    for i, (d, hi, lo, k) in enumerate(days):
        y = 1 + i * 11
        cv.text(d, 1, y, GRY)
        if FC_HI_R + 1 - tw(hi) >= FC_ICON_X + 14 + 1: icon(cv, k, FC_ICON_X, y - 1)
        rtext(cv, hi, FC_HI_R, y, WHT)
        rtext(cv, lo, FC_LO_R, y, TEAL)
    if pops is None:
        return [('', cv, 0)]
    cv2 = Canvas()
    for i, ((d, _, _, k), pop) in enumerate(zip(days, pops)):
        y = 1 + i * 11
        cv2.text(d, 1, y, GRY)
        icon(cv2, 'snow' if k == 'snow' else 'rain', FC_ICON_X, y - 1)
        rtext(cv2, pop, FC_LO_R, y, WHT)
    return [('', cv, 4000), ('_p2', cv2, 4000)]

def sun_moon(rise='7:15A', set_='4:33P', gray='3:50P', frac=0.27, waxing=True, south=False, pct=None, word=None,
             primary=AMB):
    """primary: the theme color (display.theme), used for the SET label."""
    cv = Canvas()
    for y, lab, col, val in ((ROW[0], "RISE", YEL, rise), (ROW[1], "SET", primary, set_), (ROW[2], "GRAY", TEAL, gray)):
        cv.text(lab, 1, y, col); rtext(cv, val, 62, y, WHT)
    cv2 = Canvas(); bar(cv2); ctext(cv2, "MOON", ROW[0], MOON)
    moon_disc(cv2, 3, 12, frac, waxing, 18, south)
    pc = pct or f"{round(frac * 100)}%"
    cv2.text(pc, 26 + (36 - tw(pc)) // 2, 12, WHT)
    w = word or ("WAXING" if waxing else "WANING")
    cv2.text(w, 24 + (39 - tw(w)) // 2, 23, GRY)
    return [('', cv, 5000), ('_p2', cv2, 4000)]

def night_sky(go=True, cloud="CLEAR 19-05", cloud_col=GRN, dark="DARK 6:52P", moon="MOON 27%", event="SETS 9:14P",
              aurora="AURORA LOW", aurora_col=GRY):
    """Page 1: the verdict bar (go: True green, False red, None = no cloud data: dark grey, IMAGING ?, never GO), the
    clear hours in tonight's astronomical darkness ("CLEAR 23-03", 24 h hours; "TOO CLOUDY" when none is clear;
    "NO CLEAR HRS" is 68 px), or "CLOUD 13%" / "CLOUD --" without hourly values, and the darkness line.
    Page 2 (2026-12-20): navy bar "MOON 27%" in the moon color, the moonrise or moonset in the dark hours
    ("SETS 9:14P", "RISES 1:05A"; "RISE 12:42A" when "RISES" does not fit; "STAYS UP" / "STAYS DOWN"), aurora."""
    cv = Canvas(); bar(cv, DGRY if go is None else GRN35 if go else RED35)
    ctext(cv, "IMAGING ?" if go is None else "IMAGING GO" if go else "NO IMAGING", ROW[0], WHT)
    ctext(cv, cloud, ROW[1], cloud_col); ctext(cv, dark, ROW[2], WHT)
    cv2 = Canvas(); bar(cv2); ctext(cv2, moon, ROW[0], MOON)
    ctext(cv2, event, ROW[1], WHT); ctext(cv2, aurora, ROW[2], aurora_col)
    return [('', cv, 4000), ('_p2', cv2, 4000)]

# Every word in the NWS event list wider than 58 px in B8, and its short form (firmware: core/screens/severe.cpp).
NWS_SHORT = {"THUNDERSTORM": "T-STORM", "TEMPERATURE": "TEMP", "CONDITIONS": "CONDX", "ADMINISTRATIVE": "ADMIN",
             "ENFORCEMENT": "ENFORCE", "RADIOLOGICAL": "RADIATION", "STAGNATION": "STAGNANT", "EARTHQUAKE": "QUAKE",
             "EVACUATION": "EVACUATE", "HYDROLOGIC": "HYDRO", "DEPRESSION": "DEPRESSN", "STATEMENT": "STATEMNT"}
NWS_TYPES = ("WARNING", "WATCH", "ADVISORY", "STATEMNT", "EMERGENCY", "ALERT", "OUTLOOK", "MESSAGE")
def event_rows(event, maxw=58):
    """At most three rows: more than that keeps the first two and the row with the event type (WARNING, WATCH, ...;
    the last row if none), so the alert color still marks what kind of alert it is."""
    ev = wrap(event, maxw)
    if len(ev) <= 3: return ev
    last = next((i for i in range(len(ev) - 1, 1, -1) if any(t in ev[i].split() for t in NWS_TYPES)), len(ev) - 1)
    return ev[:2] + [ev[last]]

def wrap(s, maxw):
    lines = []
    for wd in s.split():
        wd = NWS_SHORT.get(wd, wd)
        if lines and tw(lines[-1] + " " + wd) <= maxw: lines[-1] += " " + wd
        else: lines.append(wd)
    return lines

def severe(event="WINTER STORM WARNING", until=("UNTIL", "6:00 PM", "TUE"), col=RED):
    """Alert: 2-px side rails pulse (full <-> 35 %); page 1 the event, page 2 when it ends."""
    def frame(lines, cols, bright):
        cv = Canvas(); rc = col if bright else pct35(col)
        cv.rect(0, 0, 1, 31, rc); cv.rect(62, 0, 63, 31, rc)
        y0 = ROW[0] + (3 - len(lines)) * 5
        for i, l in enumerate(lines): ctext(cv, l, y0 + i * 11, cols[i])
        return cv
    ev = event_rows(event, 58)
    evc = [WHT] * (len(ev) - 1) + [col]
    return [('', frame(ev, evc, True), 600), ('_dim', frame(ev, evc, False), 400),
            ('_p2', frame(list(until), [GRY, WHT, WHT], True), 600), ('_p2dim', frame(list(until), [GRY, WHT, WHT], False), 400)]

def bands(sfi="152", k="2", day=True, rows=(("80-40", "GOOD"), ("30-20", "GOOD"), ("17-15", "FAIR"), ("12-10", "POOR"))):
    """The rating for now: day ratings while the sun is up at the station, night ratings after sunset (owner decision
    4). The bar says which with a picture between SFI and K: the sun (clear) or the moon (clear_night), dropped if
    SFI and K leave less than 16 px. Unknown rating: '--' in grey."""
    col = {'GOOD': GRN, 'FAIR': YEL, 'POOR': RED}; pages = []
    for p in range(2):
        cv = Canvas(); bar(cv)
        left = cv.text("SFI " + sfi, 1, ROW[0], WHT) - 1; kx = 63 - tw("K" + k); rtext(cv, "K" + k, 62, ROW[0], WHT)
        if kx - left >= 16: icon(cv, 'clear' if day else 'clear_night', left + (kx - left - 14) // 2, 0)
        for i, (b, r) in enumerate(rows[p * 2:p * 2 + 2]):
            cv.text(b, 1, ROW[1 + i], WHT); rtext(cv, r, 62, ROW[1 + i], col.get(r, GRY))
        pages.append(('' if p == 0 else '_p2', cv, 4000))
    return pages

def space(l1="KP 6.3", g="G2", l2="MODERATE", flare="FLARE M1.2", aurora="AURORA LOW", col=AMB, barc=AMB35,
          aurora_col=GRY):
    """G3 and up: col RED, barc RED35. Page 1's bar pulses (barc <-> 35 % of it); page 2 is steady."""
    pages = []
    for suf, on in (('', True), ('_dim', False)):
        cv = Canvas(); bar(cv, barc if on else pct35(barc)); ctext(cv, "SPACE WX", ROW[0], WHT)
        cv.text(l1, 1, ROW[1], WHT); rtext(cv, g, 62, ROW[1], col); ctext(cv, l2, ROW[2], col)
        pages.append((suf, cv, 600 if on else 400))
    cv = Canvas(); bar(cv, barc); ctext(cv, "SPACE WX", ROW[0], WHT)
    ctext(cv, flare, ROW[1], WHT); ctext(cv, aurora, ROW[2], aurora_col)
    pages.append(('_p2', cv, 4000))
    return pages

ONAIR_BANNER = (0, 0, 63, 19)
def onair(freq="14.074", mode="FT8", band="20M", primary=AMB):
    """ON AIR at 2x on red; the bottom row is "14.074 FT8 20M" (owner decision 5), which is 75 px in B8 and does not
    fit 62. So the frequency stays put and the word beside it pages: mode (green) on page 1, band (teal) on page 2,
    4 s each. The banner pulses on page 1 for the first transmit cycle only (rule 10). ON AIR holds for the whole QSO
    (2026-12-08 owner decision): between his transmissions (receiving, Enable TX on) the banner is a steady 35 % red,
    both pages (_rx, _rx_p2); full red only while he is actually transmitting. The banner text keeps at least
    1 px from every panel edge (asserted below). primary: the theme color, for the frequency."""
    pages = []
    for suf, word, wc, on in (('', mode, GRN, True), ('_dim', mode, GRN, False), ('_p2', band, TEAL, True),
                              ('_rx', mode, GRN, False), ('_rx_p2', band, TEAL, False)):
        cv = Canvas(); cv.rect(*ONAIR_BANNER, RED if on else RED35)
        ctext(cv, "ON AIR", 2, WHT, B8, scale=2)
        spread(cv, [(freq, primary), (word, wc)], 23, 4, 59)
        pages.append((suf, cv, 600 if on else (400 if suf == '_dim' else 4000)))
    x0 = W // 2 - tw("ON AIR", B8, 2) // 2; x1 = x0 + tw("ON AIR", B8, 2) - 1
    assert x0 >= 1 and x1 <= W - 2 and 2 + 16 - 1 <= ONAIR_BANNER[3] - 1, "ON AIR banner text margin"
    return pages

def decodes(lines=(("JA1XYZ", "-12", 'cq'), ("K9ABC", "-07", 'me'), ("EA8AB", "+03", 'watch'))):
    """Callsign view: one station per row, newest at the bottom. cq = green, watch list = magenta,
    calling W2MXL = yellow on a 35 % yellow bar with a pointer (shape, not only color). No inverse
    (dark-on-lit) text: its 1-px gaps become 1-px lit lines."""
    cv = Canvas()
    for i, (call, snr, kind) in enumerate(lines):
        y = ROW[i]; c = {'cq': GRN, 'me': YEL, 'watch': MAG}[kind]; x = 1
        if kind == 'me':
            cv.rect(0, y - 1, 63, y + 8, YEL35)
            for j, wd in enumerate((1, 2, 3, 4, 4, 3, 2, 1)): cv.rect(0, y + j, wd - 1, y + j, YEL)
            x = 6
        cv.text(call, x, y, c)
        if x + tw(call) + 4 + tw(snr) <= 63: rtext(cv, snr, 62, y, c if kind == 'me' else WHT)
    return [('', cv, 0)]

def decode_call(call="K9ABC", snr="-07"):
    """Tier-1 alert: a station is calling him. The bar pulses (full <-> 35 %) for the 10 s it is up (rule 10); the call
    is at 2x, or B8 when 2x is wider than 62 px (compound calls). The report is left out: the call is the news."""
    pages = []
    for suf, on in (('', True), ('_dim', False)):
        # "CALLING YOU" is 63 px in B8: a 3 px word gap (not the 4 px space) makes it 62, x 1..62 (edge rule)
        cv = Canvas(); bar(cv, YEL35 if on else pct35(YEL35))
        cv.text("CALLING", 1, ROW[0], WHT); cv.text("YOU", 1 + tw("CALLING") + 3, ROW[0], WHT)
        if tw(call, B8, 2) <= 62: ctext(cv, call, 13, YEL, B8, scale=2)
        else: ctext(cv, call, 17, YEL)
        pages.append((suf, cv, 600 if on else 400))
    return pages

def testcard():
    """For the panel: the same words in B8, F5 (v1 headline), S5 and F3 (v1 small). Read it from the chair."""
    cv = Canvas(); cv.text("RISE 12%", 1, 0, WHT); cv.text("RISE 12", 1, 10, WHT, F5)
    cv.text("RISE 12% W2MXL", 1, 19, WHT, S5); cv.text("RISE 12% W2MXL", 1, 26, WHT, F3)
    cv2 = Canvas(); cv2.text("80-40 GOOD", 1, ROW[0], GRN); cv2.text("17-15 FAIR", 1, ROW[1], YEL); cv2.text("12-10 POOR", 1, ROW[2], RED)
    cv3 = Canvas(); cv3.text("R A K 8 B", 1, ROW[0], WHT); cv3.text("0 O D Q 5 S", 1, ROW[1], AMB); cv3.text("TEAL", 1, ROW[2], TEAL); rtext(cv3, "GRAY", 62, ROW[2], GRY)
    return [('', cv, 5000), ('_p2', cv2, 5000), ('_p3', cv3, 5000)]

COMPACT_LINES = (("CQ JA1XYZ PM95", 'cq'), ("W2MXL K9ABC -12", 'me'), ("CQ DX EA8AB IL18", 'watch'),
                 ("K1ABC W9XYZ R-07", 'other'))
def decodes_compact(head="FT8 20M", tx=False, lines=COMPACT_LINES, primary=AMB):
    """Opt-in compact view (wsjtx.compactDecodes): the v1 layout, 4 lines of full message text in S5, newest at the
    bottom, single-pixel strokes. RX (green) or TX (red) in the bar. As in v1 the lines use the full 64 px (rule 3:
    the opt-in screen is exempt from the bold and edge rules); a longer message drops whole words from the end."""
    cv = Canvas(); cv.rect(0, 0, 63, 6, NAVY); cv.text(head, 1, 1, primary, S5)
    st = "TX" if tx else "RX"
    cv.text(st, 62 - tw(st, S5) + 1, 1, RED if tx else GRN, S5)
    for i, (t, kind) in enumerate(lines[-4:]):
        cv.text(t, 0, 8 + i * 6, {'cq': GRN, 'me': YEL, 'watch': MAG, 'other': GRY}[kind], S5)
    return [('', cv, 0)]

def logged(call="K9ABC"):
    """Brief confirmation when WSJT-X logs a QSO (SPEC section 4): the decode_call pattern (bar word + call at 2x) in
    green, so the two read alike: the bar word says which one it is (rule 6). Steady: a confirmation, not an alert."""
    cv = Canvas(); bar(cv, GRN35); ctext(cv, "LOGGED", ROW[0], WHT)
    if tw(call, B8, 2) <= 62: ctext(cv, call, 13, GRN, B8, scale=2)
    else: ctext(cv, call, 17, GRN)
    return [('', cv, 0)]

def pick_fit(cands, maxw=62):
    """The first candidate that fits (firmware pickFit); the last one if none does."""
    for c in cands:
        if tw(c) <= maxw: return c
    return cands[-1]

def today_far(d, unit="MI"):
    """The farthest station heard: "FAR 640 MI"; "FAR 6,754MI"; "FAR 12430MI"; "12430MI" (firmware buildToday)."""
    n = f"{d:,}"
    return pick_fit([f"FAR {n} {unit}", f"FAR {n}{unit}", f"FAR {d}{unit}", f"{d}{unit}"])

def today(qsos="12", last="LAST K9ABC", heard="23", far=None):
    """My station today (2026-12-20), from WSJT-X only. The value grid: navy bar, B12 number + teal label, grey line.
    Page 1 "TODAY": contacts logged since local midnight and the last call worked (just the call when "LAST <call>"
    does not fit). Page 2 "LAST 15 MIN": distinct stations heard on the current band in the last 15 minutes and the
    farthest that sent a grid ("ON 20M" when none did). qsos=None or heard=None leaves that page out.
    Default far: the demo's 10,877 km (FN20 to PM95, square centres) in miles."""
    far = far or today_far(round(10877 * 0.621371))
    pages = []
    for suf, title, num, label, sub in (('', "TODAY", qsos, "QSOS", last), ('_p2', "LAST 15 MIN", heard, "HEARD", far)):
        if num is None: continue
        pages.append(('_p2' if pages else '', clock_page(title, num, label, sub, WHT), 5000))
    return pages


# ---------------------------------------------------------------------------------------- system screens
# Not in the rotation: the board shows them over everything else (WiFi setup portal, no WiFi, safe mode, update).
def split_word(s, maxw=62):
    """A name wider than a row splits after its last '-' that leaves a fitting first part (W2MXL-BOARD is 69 px)."""
    if tw(s) <= maxw: return [s]
    for i in range(len(s) - 1, 0, -1):
        if s[i] == '-' and tw(s[:i + 1]) <= maxw: return [s[:i + 1], s[i + 1:]]
    return [s]

def wifi_setup(ssid="W2MXL-BOARD"):
    """Portal open. Page 1 says what to do, page 2 the network name (in yellow, split at the dash: it is 69 px).
    Two pages, 4 s each, for as long as the portal is open."""
    cv = Canvas(); bar(cv); ctext(cv, "WIFI SETUP", ROW[0], WHT)
    ctext(cv, "ON A PHONE", ROW[1], WHT); ctext(cv, "JOIN WIFI", ROW[2], WHT)
    cv2 = Canvas(); bar(cv2); ctext(cv2, "JOIN WIFI", ROW[0], WHT)
    parts = split_word(ssid)
    if len(parts) == 1: ctext(cv2, parts[0], ROW[1] + 5, YEL)
    else: ctext(cv2, parts[0], ROW[1], YEL); ctext(cv2, parts[1], ROW[2], YEL)
    return [('', cv, 4000), ('_p2', cv2, 4000)]

def wifi_failed():
    """The portal is open again because the saved network has never connected (a mistyped password, a 5 GHz-only
    network): this page comes first, then the two wifi_setup pages, 4 s each, for as long as the portal is open.
    Amber bar: a warning, as NO WIFI."""
    cv = Canvas(); bar(cv, AMB35); ctext(cv, "WIFI FAILED", ROW[0], WHT)
    ctext(cv, "CHECK THE", ROW[1], WHT); ctext(cv, "PASSWORD", ROW[2], YEL)
    return [('', cv, 4000)]

def no_wifi(down="DOWN 5 MIN"):
    """The saved network has been down a while: shown for 4 s once a minute between the screens (the clock and the
    last good data keep going), so an old forecast is explained. Amber bar: a warning, not an alarm."""
    cv = Canvas(); bar(cv, AMB35); ctext(cv, "NO WIFI", ROW[0], WHT)
    ctext(cv, "RETRYING", ROW[1], WHT); ctext(cv, down, ROW[2], GRY)
    return [('', cv, 0)]

def safe_mode(call="W2MXL", primary=AMB):
    cv = Canvas(); bar(cv); ctext(cv, call, ROW[0], primary)
    ctext(cv, "SAFE MODE", ROW[1], YEL); ctext(cv, "RECOVERING", ROW[2], GRY)
    return [('', cv, 0)]

def split_ip(ip, maxw=62):
    """An IP address wider than a row splits after its second dot ("192.168." / "100.200")."""
    if tw(ip) <= maxw: return [ip]
    p = ip.split('.')
    return ['.'.join(p[:2]) + '.', '.'.join(p[2:])] if len(p) == 4 else [ip]

def address(host="W2MXL", ip="192.168.1.50"):
    """Where the setup page is: for 10 s after Wi-Fi connects at power-on, and again on a short press of BOOT.
    Page 1 the name (upper case: B8 has no lower case; mDNS names ignore case) over ".LOCAL", page 2 the IP address
    (split at a dot when it does not fit one row). 5 s each. The firmware leaves page 1 out when the name is wider
    than a row (it would have to be cut, and a cut name is a wrong address)."""
    cv = Canvas(); bar(cv); ctext(cv, "SETUP PAGE", ROW[0], WHT)
    ctext(cv, host, ROW[1], YEL); ctext(cv, ".LOCAL", ROW[2], YEL)
    cv2 = Canvas(); bar(cv2); ctext(cv2, "IP ADDRESS", ROW[0], WHT)
    parts = split_ip(ip)
    if len(parts) == 1: ctext(cv2, parts[0], ROW[1] + 5, YEL)
    else: ctext(cv2, parts[0], ROW[1], YEL); ctext(cv2, parts[1], ROW[2], YEL)
    return [('', cv, 5000), ('_p2', cv2, 5000)]

def boot_hold(secs=3):
    """BOOT held for more than 1 s: counts down to the Wi-Fi and page password reset at 5 s. Letting go before then
    goes back to the screen that was up. Amber bar: a warning."""
    cv = Canvas(); bar(cv, AMB35); ctext(cv, "HOLD TO", ROW[0], WHT)
    ctext(cv, "RESET WIFI", ROW[1], WHT); ctext(cv, f"{secs} SECOND{'' if secs == 1 else 'S'}", ROW[2], YEL)
    return [('', cv, 0)]

def pin_notice(pinned=True):
    """BOOT pressed twice (two short presses within 0.4 s): the screen that was up stays (PINNED) for an hour, or the
    rotation carries on again (UNPINNED). Shown for 2 s over whatever is up; the rotation runs on underneath."""
    cv = Canvas(); bar(cv)
    if pinned:
        ctext(cv, "PINNED", ROW[0], WHT); ctext(cv, "SCREEN", ROW[1], WHT); ctext(cv, "FOR 1 HOUR", ROW[2], YEL)
    else:
        ctext(cv, "UNPINNED", ROW[0], WHT); ctext(cv, "BACK TO THE", ROW[1], WHT); ctext(cv, "ROTATION", ROW[2], WHT)
    return [('', cv, 0)]

def power_reset():
    """The third quick power-cycle in a row (each on for 2 to 10 s): shown for 3 s while the board forgets its saved
    Wi-Fi (the page password is kept), then it restarts into WIFI SETUP. Red bar: it is happening now, as RESETTING."""
    cv = Canvas(); bar(cv, RED35); ctext(cv, "WIFI RESET", ROW[0], WHT)
    ctext(cv, "POWERED ON", ROW[1], WHT); ctext(cv, "3 TIMES", ROW[2], YEL)
    return [('', cv, 0)]

def resetting():
    """BOOT held 5 s: shown for 1.5 s while the board forgets its Wi-Fi and page password, then it restarts into
    WIFI SETUP. Red bar: it is happening now."""
    cv = Canvas(); bar(cv, RED35); ctext(cv, "RESETTING", ROW[0], WHT)
    ctext(cv, "WIFI AND", ROW[1], WHT); ctext(cv, "PASSWORD", ROW[2], WHT)
    return [('', cv, 0)]

UPD_TRACK = (2, 25, 36, 28)   # x0, y0, x1, y1 of the progress track; the percent is right-aligned beside it
def updating(pct=42):
    """OTA download: what is happening, what not to do, and how far. "DON'T UNPLUG" is 68 px: LEAVE IT ON (60).
    A non-zero fill is at least 2 px wide (rule 2)."""
    cv = Canvas(); bar(cv); ctext(cv, "UPDATING", ROW[0], WHT)
    ctext(cv, "LEAVE IT ON", ROW[1], WHT)
    x0, y0, x1, y1 = UPD_TRACK
    cv.rect(x0, y0, x1, y1, DGRY)
    if pct > 0: cv.rect(x0, y0, max(x0 + 1, x0 + (x1 - x0) * pct // 100), y1, GRN)
    rtext(cv, f"{pct}%", 62, ROW[2], WHT)
    return [('', cv, 0)]

# The S5 versions they replace (system.cpp before Phase 3), for the comparison sheets only.
def _old_wifi():
    cv = Canvas(); cv.rect(0, 0, 63, 6, NAVY)
    for t, y, c in (("WIFI SETUP", 1, WHT), ("ON PHONE JOIN", 9, GRY), ("W2MXL-BOARD", 15, YEL), ("SETUP PAGE", 21, GRY),
                    ("OPENS BY ITSELF", 27, GRY)):
        ctext(cv, t, y, c, S5)
    return cv
def _old_safe():
    cv = Canvas(); cv.rect(0, 0, 63, 8, NAVY); ctext(cv, "W2MXL", 1, AMB, F5)
    ctext(cv, "SAFE MODE", 13, YEL, S5); ctext(cv, "RECOVERING", 21, GRY, S5)
    return cv
def _old_updating():
    cv = Canvas(); cv.rect(0, 0, 63, 6, NAVY); ctext(cv, "UPDATING", 1, WHT, S5); ctext(cv, "DO NOT UNPLUG", 10, GRY, S5)
    cv.rect(2, 18, 61, 21, DGRY); cv.rect(2, 18, 2 + 59 * 42 // 100, 21, GRN); ctext(cv, "42%", 25, WHT, S5)
    return cv

# ------------------------------------------------------------------------------------------ Phase 4
# Watch alerts (watched DX call / DXCC, watched POTA call / park) share one treatment: a magenta bar at 35 % (the
# watch-list color of the decodes) that pulses for the first 10 s, a white star pictogram in it (shape, not only
# color: rule 6), and the watched item in magenta. 14x10, every stroke >= 2 px.
MAG35 = pct35(MAG); TEAL35 = pct35(TEAL)
STAR = ["......##......",
        ".....####.....",
        ".....####.....",
        "##############",
        ".############.",
        "...########...",
        "...########...",
        "..####..####..",
        "..###....###..",
        ".###......###."]

def picto(cv, rows, x, y, c):
    for gy, row in enumerate(rows):
        for gx, ch in enumerate(row):
            if ch == '#': cv.set(x + gx, y + gy, c)

def watch_bar(cv, left, right, on=True):
    """Magenta alert bar: `left` at x1, `right` ending at x62, the star centred in the gap between them. When the gap
    is under 16 px the right word drops (the star is the alert cue and stays)."""
    bar(cv, MAG35 if on else pct35(MAG35))
    lx = cv.text(left, 1, ROW[0], WHT) - 1
    rx = 63 - tw(right) if right else 63
    if rx - lx < 16: right, rx = '', 63
    if right: rtext(cv, right, 62, ROW[0], WHT)
    picto(cv, STAR, lx + (rx - lx - 14) // 2, 0, WHT)

def freq_mode(cv, freq, mode, y, primary=AMB):
    """The POTA / DX bottom row: frequency (theme color, amber by default) left, mode (white) right, spread over x4..59
    as in the approved POTA screen. Wider (28.074 RTTY is 63 px with a word space): x1..62 with a 3 px gap (the CALLING
    YOU precedent); then the mode drops its trailing digits (MSK144 -> MSK); then the mode drops and the frequency
    centres."""
    if not mode: ctext(cv, freq, y, primary); return
    if tw(freq) + 4 + tw(mode) <= 56: spread(cv, [(freq, primary), (mode, WHT)], y, 4, 59); return
    for m in (mode, mode.rstrip("0123456789")):
        if m and tw(freq) + 3 + tw(m) <= 62: cv.text(freq, 1, y, primary); rtext(cv, m, 62, y, WHT); return
    ctext(cv, freq, y, primary)

def pota(ref="US-1234", call="N1ABC", st="NY", freq="14.062", mode="CW", watch=None, primary=AMB):
    """watch=None: the approved tier-2 screen. watch='call' or 'park': tier-1 alert, the same layout under the magenta
    watch bar (star, pulsing on both pages for the first 10 s) with the watched item in magenta."""
    pages = []
    for suf, mid, mc, which in (('', call, WHT, 'call'), ('_p2', ref, GRN, 'park')):
        for on in ((True,) if not watch else (True, False)):
            cv = Canvas()
            if watch: watch_bar(cv, "POTA", st, on)
            else: bar(cv, GRN35); cv.text("POTA", 1, ROW[0], WHT); rtext(cv, st, 62, ROW[0], WHT)
            ctext(cv, mid, ROW[1], MAG if watch == which else mc)
            freq_mode(cv, freq, mode, ROW[2], primary)
            pages.append((suf + ('' if on else ('_dim' if not suf else 'dim')), cv, 3000 if not watch else (600 if on else 400)))
    return pages

def pota_watch(ref="US-1234", call="N1ABC", st="NY", freq="14.062", mode="CW", watch='call', primary=AMB):
    return pota(ref, call, st, freq, mode, watch, primary)

# ---- DX spot. Country names from the spot feed (HamQTH "Dominican Rep.", cty.dat "Fed. Rep. of Germany") are fitted
# to one 62 px row by country_short(): fixed table, then word abbreviations, then rules, then a glyph cut.
DX_SHORT = {   # normalised name (upper case, no '.', '&' -> AND) -> short form; every value fits 62 px
    "UNITED STATES": "USA", "UNITED STATES OF AMERICA": "USA", "FED REP OF GERMANY": "GERMANY",
    "FEDERAL REPUBLIC OF GERMANY": "GERMANY", "EUROPEAN RUSSIA": "RUSSIA EU", "ASIATIC RUSSIA": "RUSSIA AS",
    "REPUBLIC OF KOREA": "S KOREA", "SOUTH KOREA": "S KOREA", "DPR OF KOREA": "N KOREA", "NORTH KOREA": "N KOREA",
    "DEM REP OF THE CONGO": "DR CONGO", "DEMOCRATIC REPUBLIC OF THE CONGO": "DR CONGO",
    "REPUBLIC OF THE CONGO": "CONGO", "CENTRAL AFRICAN REPUBLIC": "C AFRICA", "CENTRAL AFRICAN REP": "C AFRICA",
    "UNITED ARAB EMIRATES": "UAE", "BOSNIA-HERZEGOVINA": "BOSNIA", "BOSNIA AND HERZEGOVINA": "BOSNIA",
    "CZECH REPUBLIC": "CZECHIA", "SLOVAK REPUBLIC": "SLOVAKIA", "DOMINICAN REP": "DOMINICAN",
    "DOMINICAN REPUBLIC": "DOMINICAN", "NETHERLANDS": "NETHERLND", "SWITZERLAND": "SWISS", "PHILIPPINES": "PHILIPPINE",
    "AFGHANISTAN": "AFGHAN", "LIECHTENSTEIN": "LIECHTNSTN", "MOZAMBIQUE": "MOZAMBIQ",
    "KYRGYZSTAN": "KYRGYZ", "TURKMENISTAN": "TURKMEN", "NEW ZEALAND": "N ZEALAND", "EL SALVADOR": "SALVADOR",
    "SOUTH AFRICA": "S AFRICA", "NORTHERN IRELAND": "N IRELAND", "SAUDI ARABIA": "SAUDI", "SOV MIL ORDER OF MALTA": "SMOM",
    "SOVEREIGN MILITARY ORDER OF MALTA": "SMOM", "UNITED NATIONS HQ": "UN HQ", "UK BASE AREAS ON CYPRUS": "UK CYPRUS",
    "UK SOVEREIGN BASE AREAS ON CYPRUS": "UK CYPRUS", "PAPUA NEW GUINEA": "PAPUA NG", "BRUNEI DARUSSALAM": "BRUNEI",
    "FEDERATED STATES OF MICRONESIA": "MICRONESIA", "MICRONESIA": "MICRONESIA", "EQUATORIAL GUINEA": "EQ GUINEA",
    "GUINEA-BISSAU": "G-BISSAU", "COTE D'IVOIRE": "IVORY CST", "SIERRA LEONE": "S LEONE", "BURKINA FASO": "BURKINA",
    "REPUBLIC OF SOUTH SUDAN": "S SUDAN", "SOUTH SUDAN": "S SUDAN", "REPUBLIC OF KOSOVO": "KOSOVO",
    "NORTH MACEDONIA": "MACEDONIA", "TIMOR - LESTE": "TIMOR", "TIMOR-LESTE": "TIMOR", "VATICAN CITY": "VATICAN",
    "FRANZ JOSEF LAND": "FJ LAND", "GUANTANAMO BAY": "GITMO", "WESTERN SAHARA": "W SAHARA", "FRENCH POLYNESIA": "F POLYNESA",
    "FRENCH GUIANA": "F GUIANA", "NEW CALEDONIA": "N CALEDNIA", "TRISTAN DA CUNHA AND GOUGH ISLANDS": "TRISTAN",
    "PRINCE EDWARD AND MARION ISLANDS": "MARION IS", "AMSTERDAM AND ST PAUL ISLANDS": "AMSTERDAM",
    "ST PIERRE AND MIQUELON": "ST PIERRE", "SAN FELIX AND SAN AMBROSIO": "SAN FELIX", "COCOS (KEELING) ISLANDS": "COCOS K",
    "COCOS KEELING ISLANDS": "COCOS K", "MINAMI TORISHIMA": "MINAMI TOR", "REVILLAGIGEDO": "REVILLA",
    "LORD HOWE ISLAND": "LORD HOWE", "MACQUARIE ISLAND": "MACQUARIE", "CHESTERFIELD ISLANDS": "CHESTERFLD",
    "JUAN FERNANDEZ ISLANDS": "FERNANDEZ", "SOUTH SHETLAND ISLANDS": "S SHETLAND", "SOUTH SANDWICH ISLANDS": "S SANDWICH",
    "SOUTH GEORGIA ISLAND": "S GEORGIA", "SOUTH ORKNEY ISLANDS": "S ORKNEY", "NORTHERN MARIANA ISLANDS": "MARIANAS",
    "ANDAMAN AND NICOBAR ISLANDS": "ANDAMAN", "LAKSHADWEEP ISLANDS": "LAKSHADWP", "INTERNATIONAL TELECOMMUNICATION UNION HQ": "ITU HQ",
    "PUERTO RICO": "PTO RICO", "AMERICAN SAMOA": "AM SAMOA", "BRITISH VIRGIN ISLANDS": "BR VIRGIN", "SINT MAARTEN": "ST MAARTEN",
    "ST BARTHELEMY": "ST BARTS", "NZ SUBANTARCTIC ISLANDS": "NZ SUBANT", "JUAN DE NOVA, EUROPA": "J DE NOVA",
    "JUAN DE NOVA": "J DE NOVA", "MARKET REEF": "MARKET RF", "SCARBOROUGH REEF": "SCARBORO", "MARTINIQUE": "MARTINIQ",
    "FERNANDO DE NORONHA": "NORONHA", "MONTENEGRO": "MONTENGRO", "KALININGRAD": "KALININGRD",
}
DX_WORDS = {"ISLANDS": "IS", "ISLAND": "IS", "SAINT": "ST", "REPUBLIC": "REP", "NORTH": "N", "SOUTH": "S",
            "EAST": "E", "WEST": "W", "NORTHERN": "N", "SOUTHERN": "S", "EASTERN": "E", "WESTERN": "W",
            "CENTRAL": "C", "FEDERAL": "FED", "DEMOCRATIC": "DEM", "MOUNT": "MT", "ARCHIPELAGO": "ARCH"}
DX_LEAD = ("FED REP OF ", "DEM REP OF ", "REP OF ", "REPUBLIC OF ", "KINGDOM OF ", "THE ")

def country_norm(name):
    s = name.upper().replace("&", "AND").replace(".", "")
    return " ".join(s.split())

def _drop_vowel(s):
    """Remove the last vowel inside the longest word (not its first or last letter): KALININGRAD -> KALININGRD."""
    ws = s.split(); i = max(range(len(ws)), key=lambda k: len(ws[k])); w = ws[i]
    for j in range(len(w) - 2, 0, -1):
        if w[j] in "AEIOU": ws[i] = w[:j] + w[j + 1:]; return " ".join(ws)
    return s[:-1]

def country_short(name, maxw=62):
    """One row, at most maxw px: 1 table; 2 as is; 3 keep the part before a comma; 4 word abbreviations (ISLANDS -> IS,
    SOUTH -> S, ...); 5 drop a leading "REPUBLIC OF" / "KINGDOM OF" / "THE"; 6 drop "(...)"; 7 keep the part before
    " AND "; 8 drop trailing words from three or more (never leaving a dangling OF / DE / DA); 9 "X IS" -> "X"; 10 drop
    inner vowels of the longest word (MONTENEGRO -> MONTENGRO); 11 cut at a glyph (unreachable in practice)."""
    s = country_norm(name)
    if s in DX_SHORT: return DX_SHORT[s]
    if tw(s) <= maxw: return s
    if "," in s: s = s[:s.index(",")].strip()
    s = " ".join(DX_WORDS.get(w, w) for w in s.split())
    for lead in DX_LEAD:
        if s.startswith(lead) and tw(s) > maxw: s = s[len(lead):]
    if "(" in s and tw(s) > maxw: s = " ".join((s[:s.index("(")] + s[s.index(")") + 1:]).split()) if ")" in s else s[:s.index("(")].strip()
    if " AND " in s and tw(s) > maxw: s = s[:s.index(" AND ")]
    while len(s.split()) >= 3 and tw(s) > maxw:
        s = s.rsplit(" ", 1)[0]
        while s.split()[-1] in ("OF", "DE", "DA", "DU", "THE", "AND", "ON"): s = s.rsplit(" ", 1)[0]
    if tw(s) > maxw and len(s.split()) == 2 and s.split()[1] in ("IS", "RF"): s = s.split()[0]   # CLIPPERTON
    while tw(s) > maxw and any(c in "AEIOU" for w in s.split() for c in w[1:-1]): s = _drop_vowel(s)
    while tw(s) > maxw: s = s[:-1]
    return s

PORTABLE = ("/P", "/M", "/MM", "/AM", "/QRP")
def fit_call(call, maxw=62):
    """A DX call keeps its prefix (it is the DX). Too wide: drop a portable suffix, then cut at a glyph."""
    for suf in PORTABLE:
        if tw(call) > maxw and call.upper().endswith(suf): call = call[:-len(suf)]
    while tw(call) > maxw: call = call[:-1]
    return call

def spot_age(minutes):
    """Firmware string for the spot age (p2 of dx_spot): JUST NOW, 1..59 MIN AGO, then N HR AGO."""
    return "JUST NOW" if minutes < 1 else f"{minutes} MIN AGO" if minutes < 60 else f"{minutes // 60} HR AGO"

def dx_spot(call="JA1XYZ", country="Japan", freq="14.025", mode="CW", age="3 MIN AGO", band="20M", watch=False,
            primary=AMB):
    """Tier 2 (as POTA): bar DX + band (the band stays on page 2, where the frequency is not shown). Page 1 the call
    (large, white) and frequency + mode; page 2 the country (teal, country_short) and the spot age (grey). "3M" was
    rejected: beside "20M" it reads as a band. watch=True is the tier-1 alert: magenta watch bar with the star,
    pulsing on both pages for the first 10 s; the call in magenta."""
    pages = []
    for suf, l2, c2, l3 in (('', fit_call(call), MAG if watch else WHT, None), ('_p2', country_short(country), TEAL, age)):
        for on in ((True,) if not watch else (True, False)):
            cv = Canvas()
            if watch: watch_bar(cv, "DX", band, on)
            else: bar(cv); cv.text("DX", 1, ROW[0], WHT); band and rtext(cv, band, 62, ROW[0], WHT)
            ctext(cv, l2, ROW[1], c2)
            if l3 is None: freq_mode(cv, freq, mode, ROW[2], primary)
            else: ctext(cv, l3, ROW[2], GRY)
            pages.append((suf + ('' if on else ('_dim' if not suf else 'dim')), cv, 4000 if not watch else (600 if on else 400)))
    return pages

def dx_watch(call="VP8PJ", country="South Orkney Islands", freq="14.023", mode="CW", age="JUST NOW", band="20M",
             primary=AMB):
    return dx_spot(call, country, freq, mode, age, band, watch=True, primary=primary)

# ---- names Bob types (nets, his own contests): up to 16 characters, one row if it fits, else two by words.
def name_rows(name, maxw=62):
    """At most two rows by pixel width (words kept whole); a single word wider than a row is cut at a glyph."""
    rows = []
    for wd in name.upper().split():
        while tw(wd) > maxw: wd = wd[:-1]
        if rows and tw(rows[-1] + " " + wd) <= maxw: rows[-1] += " " + wd
        else: rows.append(wd)
    return rows[:2] or [""]

def freq_line(cv, freq, offset, y, primary=AMB):
    """146.940 - : frequency in the theme color (amber by default), repeater offset white, centred together. offset ''
    = simplex / HF."""
    s = freq + (" " + offset if offset else "")
    x = W // 2 - tw(s) // 2
    x = cv.text(freq, x, y, primary)
    if offset: cv.text(offset, x + tw(" ") + 1, y, WHT)

def _net_pages(name, day, when, freq, offset, tone, barc, head, alert, wcol, primary=AMB):
    """Shared by net and net_soon. Page 1: name (+ when on row 3 when the name takes one row). Page 2: frequency +
    offset, tone. A two-row name moves `when` to page 2 row 2 and the frequency to row 3; the tone drops (it is in
    the radio's memory channel; least important). A lone line centres between rows 2 and 3 (y 17)."""
    rows = name_rows(name)
    p1 = [(r, WHT) for r in rows] + ([(when, wcol)] if len(rows) == 1 else [])
    p2 = ([('F', None)] + ([(tone, GRY)] if tone else [])) if len(rows) == 1 else [(when, wcol), ('F', None)]
    pages = []
    for suf, lines in (('', p1), ('_p2', p2)):
        for on in ((True, False) if alert else (True,)):
            cv = Canvas(); bar(cv, barc if on else pct35(barc))
            if day: cv.text(head, 1, ROW[0], WHT); rtext(cv, day, 62, ROW[0], WHT)
            else: ctext(cv, head, ROW[0], WHT)
            ys = [ROW[1] + 5] if len(lines) == 1 else [ROW[1], ROW[2]]
            for (s, c), y in zip(lines, ys):
                if s == 'F': freq_line(cv, freq, offset, y, primary)
                else: ctext(cv, s, y, c)
            pages.append((suf + ('' if on else ('_dim' if not suf else 'dim')), cv, 4000 if not alert else (600 if on else 400)))
    return pages

def net(name="ARES NET", when=("WED", "8:00 PM"), freq="146.940", offset="-", tone="PL 100.0", primary=AMB):
    """Ambient next net. when = (day word: TODAY / TMRW / MON..SUN, time or countdown: "8:00 PM" / "20:00" /
    "IN 45 MIN" in the last hour). Bar NET + day word (NAVY)."""
    return _net_pages(name, when[0], when[1], freq, offset, tone, NAVY, "NET", False, WHT, primary)

def net_soon(name="ARES NET", mins=5, freq="146.940", offset="-", tone="PL 100.0", primary=AMB):
    """Tier-1 alert 5 minutes before: "NET IN 5 MIN" is 66 px, so the bar says NET SOON (teal 35 %, pulsing the first
    10 s, both pages) and the countdown is the yellow row under the name. 0 min: STARTING."""
    when = "STARTING" if mins <= 0 else f"IN {mins} MIN"
    return _net_pages(name, None, when, freq, offset, tone, TEAL35, "NET SOON", True, YEL, primary)

# ---- contest (ambient, off by default)
# Display names for the built-in list (one row each, asserted); the firmware's contest table should use these.
CONTEST_NAMES = ("CQ WW CW", "CQ WW SSB", "CQ WW RTTY", "CQ WPX CW", "CQ WPX SSB", "CQ 160 CW", "CQ 160 SSB", "ARRL DX CW",
                 "ARRL DX SSB", "ARRL 10M", "ARRL 160M", "ARRL SS CW", "ARRL SS SSB", "ARRL RTTY", "IARU HF", "FIELD DAY",
                 "WINTER FD", "NAQP CW", "NAQP SSB", "NAQP RTTY", "WAE CW", "WAE SSB", "STEW PERRY")
def contest_when(minutes, live):
    """Countdown string: before the start IN 45 MIN / IN 30 HR / IN 3 DAYS (days from 48 h); live 45 MIN LEFT /
    6 HR LEFT / 3 DAYS LEFT (12D LEFT when 10 days or more). Words, not "3D 4H": 3D reads as three-D and H / M as units of something else."""
    if minutes < 60: n, u = minutes, "MIN"
    elif minutes < 48 * 60: n, u = minutes // 60, "HR"
    else: n, u = minutes // (24 * 60), "DAYS"
    s = f"{n} {u} LEFT" if live else f"IN {n} {u}"
    return s if tw(s) <= 62 else f"{n}D LEFT"          # "12 DAYS LEFT" is 65 px (only Bob's own long events)

def contest(name="CQ WW CW", countdown="IN 3 DAYS", live=False):
    """Bar CONTEST (NAVY) or, while it runs, CONTEST ON (green 35 %: on the air; the word ON and the LEFT countdown
    say it, not only the color). Row 2 the name, row 3 the countdown. A name Bob typed that needs two rows takes rows
    2-3 and the countdown pages to page 2 (centred, y 17). Steady: ambient."""
    rows = name_rows(name); col = GRN if live else WHT
    def frame(lines):
        cv = Canvas(); bar(cv, GRN35 if live else NAVY); ctext(cv, "CONTEST ON" if live else "CONTEST", ROW[0], WHT)
        ys = [ROW[1] + 5] if len(lines) == 1 else [ROW[1], ROW[2]]
        for (s, c), y in zip(lines, ys): ctext(cv, s, y, c)
        return cv
    if len(rows) == 1: return [('', frame([(rows[0], YEL), (countdown, col)]), 0)]
    return [('', frame([(r, YEL) for r in rows]), 4000), ('_p2', frame([(countdown, col)]), 4000)]

# ---- milestone and logbook
def milestone(n="10,000"):
    """Tier-1 celebration, once per milestone: the total in B12 (yellow; 7 digits "1,000,000" is 61 px) over
    QSOS! between two stars. The stars pulse (full <-> 35 %) for the 10 s, not the text."""
    pages = []
    for suf, on in (('', True), ('_dim', False)):
        cv = Canvas(); ctext(cv, n, 3, YEL, B12)
        sc = YEL if on else YEL35
        picto(cv, STAR, 2, 19, sc); picto(cv, STAR, 48, 19, sc)
        ctext(cv, "QSOS!", 20, WHT)
        pages.append((suf, cv, 600 if on else 400))
    return pages

def logbook_togo(n, target):
    """Row 2 of the logbook: "158 TO 10K"; too wide "99,999 TO GO"; then "NEXT 100K" (the bar shows how far)."""
    for s in (f"{n:,} TO {target}", f"{n:,} TO GO", f"NEXT {target}"):
        if tw(s) <= 62: return s
    return f"NEXT {target}"

def logbook_cfm(n):
    s = f"{n:,} CFM"
    return s if tw(s) <= 62 else f"{n / 1e6:.1f}M CFM"

def logbook(total="9,842", togo="158 TO 10K", cfm="5,544 CFM", frac=0.9842, primary=AMB):
    """cfm=None (count source manual + WSJT-X, or no confirmed count known): one page, total + progress only. QSOS
    beside the total drops when it does not fit (a total of 10,000 or more is 42 px in B12: 69 px with the label);
    the total then centres alone (rule: drop the least important item on the row, never shrink)."""
    pages = []
    lines = (('', togo, GRN),) + ((('_p2', cfm, GRY),) if cfm else ())
    for suf, line, col in lines:
        cv = Canvas()
        w = tw(total, B12) + 3 + tw("QSOS")
        if w <= 62:
            x = cv.text(total, (W - w) // 2, 1, WHT, B12) + 2
            cv.text("QSOS", x, 5, primary)
        else: ctext(cv, total, 1, WHT, B12)
        ctext(cv, line, 16, col)
        cv.rect(2, 27, 61, 30, DGRY)
        if frac > 0: cv.rect(2, 27, 2 + max(1, int(59 * min(1, frac))), 30, GRN)   # fill >= 2 px (rule 2)
        pages.append((suf, cv, 4000 if cfm else 0))
    return pages


# Long and awkward entity names (HamQTH and cty.dat spellings) for the fit test.
DX_TEST_NAMES = ["Fed. Rep. of Germany", "Central African Republic", "Dem. Rep. of the Congo", "Dominican Rep.",
    "United States", "Netherlands", "Philippines", "Switzerland", "Liechtenstein", "Afghanistan", "Turkmenistan",
    "Kyrgyzstan", "Montenegro", "Mozambique", "El Salvador", "New Zealand", "South Africa", "Saudi Arabia",
    "Sov Mil Order of Malta", "Tristan da Cunha & Gough Islands", "Prince Edward & Marion Islands",
    "Amsterdam & St. Paul Islands", "Cocos (Keeling) Islands", "Wallis & Futuna Islands", "Turks & Caicos Islands",
    "St. Kitts & Nevis", "Antigua & Barbuda", "Trinidad & Tobago", "Saba & St. Eustatius", "Sao Tome & Principe",
    "Heard Island", "Juan de Nova, Europa", "Agalega & St. Brandon", "Andaman & Nicobar Islands",
    "Northern Mariana Islands", "Federated States of Micronesia", "Baker & Howland Islands",
    "Palmyra & Jarvis Islands", "San Andres & Providencia", "South Sandwich Islands", "South Shetland Islands",
    "British Virgin Islands", "UK Base Areas on Cyprus", "Bosnia-Herzegovina", "Republic of South Sudan",
    "International Telecommunication Union HQ", "Kerguelen Islands", "Galapagos Islands", "Ogasawara",
    "Lakshadweep Islands", "Chesterfield Islands", "Juan Fernandez Islands", "Minami Torishima", "Timor - Leste",
    "Guinea-Bissau", "Cote d'Ivoire", "Equatorial Guinea", "Papua New Guinea", "Revillagigedo", "Franz Josef Land",
    "European Russia", "Asiatic Russia", "Ceuta & Melilla", "St. Pierre & Miquelon", "Svalbard", "Ascension Island",
    "Western Kiribati", "Pitcairn Island", "Clipperton Island", "Christmas Island", "US Virgin Islands",
    "Market Reef", "Kaliningrad", "Mount Athos", "Balearic Islands", "Glorioso Islands", "Scarborough Reef",
    "Desecheo Island", "Sint Maarten", "Falkland Islands", "Fernando de Noronha", "St. Peter & St. Paul",
    "Trindade & Martim Vaz", "American Samoa", "Puerto Rico", "West Malaysia", "East Malaysia", "United Nations HQ",
    "Kingdom of Eswatini", "Republic of the Congo", "Montserrat", "Martinique", "St. Barthelemy", "Saint Martin",
    "Auckland & Campbell Islands", "N.Z. Subantarctic Islands", "Rep. of South Sudan", "Czech Republic",
    "Slovak Republic", "North Macedonia", "Saint Kitts and Nevis", "Lord Howe Island", "Macquarie Island",
    "San Felix & San Ambrosio", "Guantanamo Bay", "Juan de Nova", "Western Sahara", "Kazakhstan", "Madagascar",
    "Mauritania", "Luxembourg", "Bangladesh", "Azerbaijan", "Lithuania", "Guatemala", "Costa Rica", "Venezuela",
    "Viet Nam"]

def assert_fits(cv, what):
    """Edge rule: nothing lit in columns 0 and 63 except bars (checked: every lit pixel there must be a bar color)."""
    bars = {NAVY, GRN35, MAG35, TEAL35, YEL35, RED35, AMB35, DGRY, pct35(MAG35), pct35(TEAL35), pct35(YEL35), pct35(GRN35)}
    for y in range(H):
        for x in (0, W - 1):
            c = cv.px[x, y]
            assert c == BLK or c in bars, f"{what}: lit pixel at the edge x={x} y={y}"

def phase5_fit_tests():
    """Custom text: whole glyphs only, never at the edge columns, every offset of the longest lines."""
    # my station today (2026-12-20): the widest numbers and lines
    for n, lab in (("9,999", "QSOS"), ("256", "HEARD")): assert tw(n, B12) + 3 + tw(lab) <= 62, n
    assert today_far(640) == "FAR 640 MI" and today_far(6754) == "FAR 6,754MI" and today_far(12430) == "FAR 12430MI"
    for t in ("TODAY", "LAST 15 MIN", "LAST W2MXL", "ON 160M"): assert tw(t) <= 62, t
    assert tw("LAST VE3ABC") > 62   # a 6-character call drops LAST
    # night sky (2026-12-20): the widest clear window and moon lines
    for t in ("CLEAR 23-03", "TOO CLOUDY", "RISES 11:42P", "RISE 12:42A", "SETS 12:42A", "RISES 23:42", "STAYS DOWN"):
        assert tw(t) <= 62, t
    assert tw("RISES 12:42A") > 62 and tw("NO CLEAR HRS") > 62
    # clock date page (2026-12-20): the widest dates
    for d in ("WED SEP 30", "THU NOV 26", "SEP 30 UTC", "NOV 28 UTC"):
        assert tw(d) <= 62, d
    # weather (2026-12-20): gusts and feels-like, the forecast's rain chance
    assert tw("WNW 12 G24") <= 62 and tw("WNW 99 G99") <= 62 and tw("FEELS -27") <= 62 and tw("FEELS 104") <= 62
    assert FC_LO_R + 1 - tw("100%") >= FC_ICON_X + 14 + 1, "100% touches the rain icon"
    assert custom_clean("Q&A at 7:30 pm*") == "Q AND A AT 7:30 PM"
    for line in (CUSTOM_LONG, "W" * 64, "73 DE W2MXL", "1" * 64, "HAPPY 60TH ANNIVERSARY TO THE BEST OPERATOR ON THE BAND"):
        end = max(0, tw(custom_clean(line)) - 62)
        for off in range(0, end + 1):
            cv = custom_text(line, off)[0][1]
            assert_fits(cv, f"custom {line[:10]} +{off}")
            assert check_bold.check_frame(cv.img) == [], f"custom text {line!r} at {off}"
    assert anniversary_years(1969, 2029) == 60 and anniversary_years(1969, 2026) is None
    assert anniversary_years(1980, 2025) is None and anniversary_years(1919, 2029) == 110
    for y, since in (("50", "1979"), ("60", "1969"), ("100", "1929"), ("110", "1919")):
        assert tw(y, B12) + 3 + tw("YEARS") <= 62, y
        for suf, cv, _ in anniversary(y, since): assert_fits(cv, f"anniversary {y}{suf}")
    assert custom_line_ms("73 TO ALL") == 4000 and custom_line_ms("73 DE W2MXL") == 4000 and custom_line_ms(CUSTOM_LONG, 5) <= 3000 + 20000

def phase4_fit_tests():
    """Worst-case strings for the Phase 4 screens. Run by main(); also importable."""
    longest = DX_TEST_NAMES
    for c in longest:
        s = country_short(c)
        assert 0 < tw(s) <= 62, f"country {c!r} -> {s!r} is {tw(s)} px"
        assert "&" not in s and len(s.replace(" ", "")) >= 3 and s.split()[-1] not in ("OF", "DE", "AND", "ST"), (c, s)
    for v in DX_SHORT.values(): assert tw(v) <= 62, v
    assert country_short("Fed. Rep. of Germany") == "GERMANY" and country_short("Trinidad & Tobago") == "TRINIDAD"
    for call in ("VP2V/W2MXL", "VK9/W2MXL/P", "3D2AG/P", "KH6/W9XYZ/QRP", "W1AW/5"):
        assert tw(fit_call(call)) <= 62, call
    for band in ("160M", "2M", ""):
        for pages in (dx_spot("VP2V/W2MXL", "Tristan da Cunha & Gough Islands", "28.074", "FT8", spot_age(59), band),
                      dx_watch("KH6/W9XYZ/QRP", "Sov Mil Order of Malta", "1.8305", "RTTY", spot_age(120), band)):
            for suf, cv, _ in pages: assert_fits(cv, f"dx {band}{suf}")
    assert tw(spot_age(59)) <= 62 and tw(spot_age(0)) <= 62
    for f, m in (("28.074", "RTTY"), ("28.074", "MSK144"), ("28.074", "OLIVIA"), ("1.830", "DIGI"), ("14.074", "")):
        for suf, cv, _ in dx_spot("K1ABC", "Japan", f, m) + pota("US-1234", "N1ABC", "NY", f, m): assert_fits(cv, f"{f} {m}")
    for suf, cv, _ in logbook("12", "9,988 TO 10K", None, 12 / 10000):
        assert check_bold.check_frame(cv.img) == [], "logbook bar fill under 2 px"
    for st in ("NY", "VE3", "DL"):
        for suf, cv, _ in pota_watch("US-12345", "VE3/W2MXL", st, "14.062", "SSB", 'park'): assert_fits(cv, f"pota_watch {suf}")
    nets16 = ["HUDSON VALLEY NE", "COUNTY ARES NET", "MORNINGCWTRAFFIC", "W2MXL SUNDAY NET", "WWWWWWWWWWWWWWWW"]
    for nm in nets16:
        assert len(nm) <= 16 and 1 <= len(name_rows(nm)) <= 2 and all(tw(r) <= 62 for r in name_rows(nm)), nm
        for when in (("TODAY", "12:30 PM"), ("TMRW", "IN 45 MIN"), ("WED", "20:00")):
            assert tw(when[1]) <= 62 and tw("NET") + 4 + tw(when[0]) <= 62
            for suf, cv, _ in net(nm, when, "1296.000", "+", "PL 100.0") + net_soon(nm, 59, "146.940", "-", "DCS 023"):
                assert_fits(cv, f"net {nm}{suf}")
    for f, o in (("146.940", "-"), ("1296.000", "+"), ("3.920", "")): assert tw(f + (" " + o if o else "")) <= 62
    assert tw("NET SOON") <= 62 and tw("IN 59 MIN") <= 62 and tw("STARTING") <= 62
    for m in (0, 59, 60, 47 * 60 + 59, 48 * 60, 30 * 24 * 60):
        for live in (False, True): assert tw(contest_when(m, live)) <= 62, contest_when(m, live)
    for nm in CONTEST_NAMES + ("WINTER FIELD DAY", "MY SPRINT 2027 X"):
        if nm in CONTEST_NAMES: assert tw(nm) <= 62, f"built-in contest name {nm!r} must fit one row"
        for live in (False, True):
            for suf, cv, _ in contest(nm, contest_when(99 * 24 * 60, live), live): assert_fits(cv, f"contest {nm}{suf}")
    assert tw("CONTEST ON") <= 62
    for n in ("1,000", "10,000", "100,000", "1,000,000", "1,234,567"):
        assert tw(n, B12) <= 62, n
        for suf, cv, _ in milestone(n): assert_fits(cv, f"milestone {n}")
    for tot, togo_n, tgt, cfm in (("1,234,567", 765433, "2M", 1234567), ("99,999", 1, "100K", 99999),
                                  ("12,345", 7655, "20K", None), ("9,842", 158, "10K", 5544)):
        s = logbook_togo(togo_n, tgt); c = logbook_cfm(cfm) if cfm else None
        assert tw(s) <= 62 and (c is None or tw(c) <= 62), (s, c)
        for suf, cv, _ in logbook(tot, s, c, 0.5): assert_fits(cv, f"logbook {tot}{suf}")
    assert logbook_togo(158, "10K") == "158 TO 10K" and logbook_togo(99999, "100K") == "NEXT 100K"
    assert logbook_cfm(1234567) == "1.2M CFM"


# ------------------------------------------------------------------------------------------ Phase 5
# ---- custom_text (ambient): Bob's own lines (display.customText, up to 5, 64 characters each), one at a time in B8 on
# one row (y 12, the middle of the panel) in the theme color. A line that fits 62 px is centred and still for 4 s. A
# wider one starts at x 1 (its first words readable at once), holds 1.5 s, moves left at display.scrollSpeed x 4 px/s
# (20 px/s at 5, the most section 7 allows) until its end is at x 62, and holds 1.5 s. Glyphs are drawn whole or not
# at all inside x 1..62: nothing is cut mid-glyph (rule 2) and the edge columns stay dark, so the moving text never
# leaves a 1-px sliver. The screen stays until every line has had one pass (longer than its dwell if need be).
CUSTOM_Y = 12
CUSTOM_STATIC_MS, CUSTOM_HOLD_MS, SCROLL_PX_PER_STEP = 4000, 1500, 4
CUSTOM_CHARS = set(B8.keys()) - {'*'}     # '*' is the degree block

def custom_clean(line):
    """Upper case; & -> AND; characters B8 does not have are left out; runs of spaces become one."""
    t = line.upper().replace("&", " AND ")
    t = "".join(c for c in t if c in CUSTOM_CHARS)
    return " ".join(t.split())

def custom_line_ms(line, speed=3):
    """How long one line is up: 4 s still, or hold + scroll + hold and at least 4 s (the firmware's customLineMs)."""
    w = tw(custom_clean(line))
    if w <= 62: return CUSTOM_STATIC_MS
    px = SCROLL_PX_PER_STEP * speed
    return max(CUSTOM_STATIC_MS, CUSTOM_HOLD_MS + -(-(w - 62) * 1000 // px) + CUSTOM_HOLD_MS)

def custom_text(line="73 TO ALL", offset=0, primary=AMB):
    """One frame of a line `offset` px into its scroll (0 = the start)."""
    cv = Canvas(); line = custom_clean(line)
    if tw(line) <= 62:
        ctext(cv, line, CUSTOM_Y, primary)
        return [('', cv, 0)]
    x = 1 - offset
    for ch in line:
        gw = tw(ch)
        if x >= 1 and x + gw - 1 <= 62: cv.text(ch, x, CUSTOM_Y, primary)
        x += gw + 1
    return [('', cv, 0)]

CUSTOM_LONG = "CLUB MEETING THURSDAY 7:30 PM AT THE FIREHOUSE - BRING A FRIEND!"
def custom_scroll(line=CUSTOM_LONG, primary=AMB):
    """A long line at the start, halfway and the end of its scroll."""
    end = tw(custom_clean(line)) - 62
    return [(suf, custom_text(line, off, primary)[0][1], 0) for suf, off in (('', 0), ('_mid', end // 2), ('_end', end))]

# ---- anniversary (tier 1 once, then ambient for the day): on the anniversary of station.licensedDate when the years
# licensed are a multiple of 5 and at least 50 (1969 -> 2029: 60). The value grid of the clock: a yellow 35 % bar with
# SINCE <year> (as the boot screen), the years in B12 (yellow, the milestone's celebration color) with YEARS beside it,
# LICENSED in the theme color below. The bar pulses for the 10 s of the alert, never the text.
def anniversary(years="60", since="1969", primary=AMB):
    pages = []
    for suf, on in (('', True), ('_dim', False)):
        cv = Canvas(); bar(cv, YEL35 if on else pct35(YEL35)); ctext(cv, "SINCE " + since, ROW[0], WHT)
        w = tw(years, B12) + 3 + tw("YEARS"); x = (W - w) // 2
        x = cv.text(years, x, VAL_Y, YEL, B12) + 2
        cv.text("YEARS", x, VAL_Y + 4, WHT)
        ctext(cv, "LICENSED", SUB_Y, primary)
        pages.append((suf, cv, 600 if on else 400))
    return pages

def anniversary_years(licensed_year, year):
    """Years to celebrate in `year` (on the day), or None: a multiple of 5, at least 50."""
    n = year - licensed_year
    return n if n >= 50 and n % 5 == 0 else None

# ---- display.theme: the primary text color. Amber by default; every amber text item that is not an alert level takes
# the theme color: the call sign (clock, boot, safe mode), frequencies (ON AIR, POTA, DX, nets and their alert
# versions), the SET label (sun and moon), QSOS (logbook), the compact decodes header. Alert colors (red, yellow,
# magenta watch, amber advisories and G1-G2 space weather) and the semantic colors (band ratings, header bars, teal,
# grey) do not change. The firmware's themeColor() is this table.
THEMES = {'amber': AMB, 'green': GRN, 'white': WHT}

def themed_screens(primary):
    """Every screen whose primary text follows the theme, drawn with the mockup inputs in `primary`. The golden frames
    take each of them in green and white (gen_expected.py); the amber ones are the mockups themselves."""
    return [('clock', clock(primary=primary)), ('boot_end', [('', boot_end(primary=primary), 0)]),
            ('safe_mode', safe_mode(primary=primary)), ('sun_moon', sun_moon(primary=primary)),
            ('onair', onair(primary=primary)), ('decodes_compact', decodes_compact(primary=primary)),
            ('pota', pota(primary=primary)), ('pota_watch', pota_watch(primary=primary)),
            ('dx_spot', dx_spot(primary=primary)), ('dx_watch', dx_watch(primary=primary)),
            ('net', net(primary=primary)), ('net_soon', net_soon(primary=primary)), ('logbook', logbook(primary=primary)),
            ('custom_text', custom_text(primary=primary)), ('custom_scroll', custom_scroll(primary=primary)),
            ('anniversary', anniversary(primary=primary))]

def night(img, level=38, day=90):
    """Rough picture of the panel at the night brightness: every channel scaled by level / day (PWM is linear in
    light; the eye is not, so the real panel looks brighter than this)."""
    return img.point(lambda v: int(v * level / day))

PHASE4 = ('dx_spot', 'dx_watch', 'pota_watch', 'net', 'net_long', 'net_soon', 'contest', 'contest_live',
          'contest_long', 'milestone', 'logbook_total', 'logbook_big')


# (name, pages, v1 mockup to compare with or None, note)
def all_screens():
    b = boot()
    return [
        ('clock', clock(), 'clock', ''),
        ('clock_big', clock_big(), 'clock', 'option: giant time, no callsign'),
        ('boot', b, 'boot', ''),
        ('weather_now', weather_now(), 'weather_now', ''),
        ('forecast', forecast(), 'forecast', ''),
        ('sun_moon', sun_moon(), 'sun_moon', ''),
        ('night_sky', night_sky(), 'night_sky', ''),
        ('severe', severe(), 'severe', ''),
        ('bands', bands(), 'bands', 'day ratings (sun up)'),
        ('bands_night', bands(day=False, rows=(("80-40", "GOOD"), ("30-20", "FAIR"), ("17-15", "POOR"), ("12-10", "POOR"))),
         'bands', 'night ratings (after sunset)'),
        ('space', space(), 'space', ''),
        ('onair', onair(), 'onair', ''),
        ('decodes', decodes(), 'decodes', 'callsign view'),
        ('decodes_compact', decodes_compact(), 'decodes', 'opt-in compact (S5, 1-px strokes)'),
        ('decode_call', decode_call(), None, 'new alert'),
        ('logged', logged(), None, 'new: QSO logged in WSJT-X'),
        ('today', today(), None, 'new [3]: my station today (WSJT-X)'),
        ('pota', pota(), 'pota', ''),
        ('testcard', testcard(), None, 'hardware test card: B8 / F5 / S5 / F3, color words, confusable glyphs'),
        ('logbook', logbook(), 'logbook', ''),
        ('wifi_setup', wifi_setup(), _old_wifi, 'system: WiFi setup portal open'),
        ('no_wifi', no_wifi(), None, 'system: new, WiFi down (4 s a minute)'),
        ('safe_mode', safe_mode(), _old_safe, 'system'),
        ('updating', updating(), _old_updating, 'system: OTA download'),
        ('address', address(), None, 'system: setup page address, 10 s after Wi-Fi connects and on a short BOOT press'),
        ('boot_hold', boot_hold(), None, 'system: BOOT held, countdown to the Wi-Fi reset'),
        ('resetting', resetting(), None, 'system: BOOT held 5 s'),
        # Phase 4 (tier in brackets)
        ('dx_spot', dx_spot(), None, 'phase 4 [2]: DX spot'),
        ('dx_watch', dx_watch(), None, 'phase 4 [1]: watched DX call or DXCC'),
        ('pota_watch', pota_watch(), 'pota', 'phase 4 [1]: watched POTA call (or park)'),
        ('net', net(), None, 'phase 4 [3]: next net'),
        ('net_long', net("HUDSON VALLEY NET", ("TODAY", "IN 45 MIN"), "147.255", "+", "PL 123.0"), None,
         'phase 4 [3]: two-row name'),
        ('net_soon', net_soon(), None, 'phase 4 [1]: net in 5 min'),
        ('contest', contest(), None, 'phase 4 [3]: next contest'),
        ('contest_live', contest("ARRL DX SSB", "6 HR LEFT", True), None, 'phase 4 [3]: contest running'),
        ('contest_long', contest("WINTER FIELD DAY", "IN 30 HR"), None, 'phase 4 [3]: two-row name'),
        ('milestone', milestone(), None, 'phase 4 [1]: milestone crossed'),
        ('logbook_total', logbook(cfm=None), 'logbook', 'phase 4: confirmed count unknown / off'),
        ('logbook_big', logbook("12,345", logbook_togo(7655, "20K"), None, 12345 / 20000), 'logbook',
         'phase 4: 5+ digit total, QSOS drops'),
        # Phase 5
        ('custom_text', custom_text(), None, 'phase 5 [3]: own message that fits: still'),
        ('custom_scroll', custom_scroll(), None, 'phase 5 [3]: own message that scrolls: start, middle, end'),
        ('anniversary', anniversary(), None, 'phase 5 [1 then 3]: license anniversary (60 years in 2029)'),
        ('pinned', pin_notice(True), None, 'phase 5 system: BOOT pressed twice, the screen stays'),
        ('unpinned', pin_notice(False), None, 'phase 5 system: BOOT pressed twice again, the rotation carries on'),
        ('power_reset', power_reset(), None, 'phase 5 system: 3 quick power-cycles, Wi-Fi setup next'),
        ('wifi_failed', wifi_failed(), None, 'system: setup portal again, the saved network never connected '
         '(then the two wifi_setup pages)'),
    ]
GIF_ORDER = {'boot': ['_f0', '_f1', '', '_end']}
NO_BOLD_CHECK = {'decodes_compact', 'testcard'}


# ------------------------------------------------------------------------------------------ exporters
def led(img, cell=CELL):
    w, h = img.size; px = img.load()
    big = Image.new("RGB", (w * cell, h * cell), (8, 8, 8)); d = ImageDraw.Draw(big)
    for y in range(h):
        for x in range(w):
            c = px[x, y]
            if c == BLK: c = (24, 24, 24)
            d.ellipse([x * cell + 1, y * cell + 1, x * cell + cell - 2, y * cell + cell - 2], fill=c)
    return big

def squint(img):
    """Rough stand-in for about one LED of defocus plus bloom (uncorrected arm's-length vision): what
    survives this is what gets read at a glance. Not a measurement; the hardware test card decides."""
    return led(img).filter(ImageFilter.GaussianBlur(CELL * 0.75)).point(lambda v: min(255, int(v * 1.6)))

def font(sz=16):
    try: return ImageFont.load_default(sz)
    except TypeError: return ImageFont.load_default()

def save_gif(path, imgs, durs):
    fr = [i.convert("P", palette=Image.ADAPTIVE, colors=64) for i in imgs]
    fr[0].save(path, save_all=True, append_images=fr[1:], duration=durs, loop=0)

BG = (50, 50, 50); PW, PH, PAD, LBL = W * CELL, H * CELL, 12, 24
def sheet(rows, title=None):
    """rows: list of lists of (label, image). One sheet, cells PW x PH with a label above each."""
    ncol = max(len(r) for r in rows); top = 34 if title else 0
    sh = Image.new("RGB", (PAD + ncol * (PW + PAD), top + len(rows) * (PH + LBL + PAD) + PAD), BG)
    d = ImageDraw.Draw(sh)
    if title: d.text((PAD, 8), title, fill=(255, 255, 255), font=font(20))
    for r, row in enumerate(rows):
        for c, (label, im) in enumerate(row):
            x = PAD + c * (PW + PAD); y = top + PAD + r * (PH + LBL + PAD)
            d.text((x, y), label, fill=(220, 220, 220), font=font(16)); sh.paste(im, (x, y + LBL))
    return sh

def font_sheet():
    specs = [("F3  3x5  v1 small (1-px strokes)", F3), ("F5  5x7  v1 headline (1-px strokes)", F5),
             ("S5  3x5  compact only: F3 with R K N M W O D 1 2 % repaired", S5),
             ("B8  5x8  bold text (2-px strokes)   * = degree", B8),
             ("B12  7x12  bold digits", B12), ("B16  10x16  big clock digits (3-px strokes)", B16)]
    blocks = []
    for label, f in specs:
        hgt = len(f['0']); cw = 96
        chars = [c for c in sorted(f, key=lambda c: (not c.isalpha(), not c.isdigit(), c)) if c != ' ']
        lines, cur = [], ""
        for ch in chars:
            if cur and tw(cur + ch, f, spacing=2) > cw - 2: lines.append(cur); cur = ""
            cur += ch
        lines.append(cur)
        samples = ["W2MXL R A K", "0 O D Q 8 B", "1 I 2 Z 5 S", "MOON 12%"] if f in (F3, F5, S5, B8) else []
        if f is B8: samples.append("34*F")
        if f in (F3, F5): samples = [s for s in samples]
        all_lines = [(l, WHT) for l in lines] + [(s, AMB) for s in samples]
        cv = Canvas(cw, len(all_lines) * (hgt + 3) + 1)
        for i, (l, col) in enumerate(all_lines):
            cv.text(l, 1, 1 + i * (hgt + 3), col, f, spacing=2 if col == WHT else 1)
        blocks.append((label, led(cv.img)))
    wmax = max(b.size[0] for _, b in blocks)
    htot = sum(b.size[1] + LBL + PAD for _, b in blocks) + PAD + 30
    sh = Image.new("RGB", (PAD * 3 + wmax * 2, htot), BG); d = ImageDraw.Draw(sh)
    d.text((PAD, 8), "Font sheet, 10x LED preview (left) and squint/defocus (right). White = every glyph, amber = confusable pairs.",
           fill=(255, 255, 255), font=font(18))
    y = 36
    for label, b in blocks:
        d.text((PAD, y), label, fill=(220, 220, 220), font=font(16))
        sh.paste(b, (PAD, y + LBL))
        sh.paste(b.filter(ImageFilter.GaussianBlur(CELL * 0.75)).point(lambda v: min(255, int(v * 1.6))), (PAD * 2 + wmax, y + LBL))
        y += b.size[1] + LBL + PAD
    return sh

def themes():
    """compare/themes.png: page 1 of every themed screen in amber, green and white, at day brightness and (darker rows)
    at the default night level 38. Raw frames of the green and white versions go to v2/raw as <screen>_<theme>."""
    rows = []
    for th in ('amber', 'green', 'white'):
        scr = themed_screens(THEMES[th])
        for name, pages in scr:
            if th != 'amber':
                for suf, cv, _ in pages:
                    cv.img.save(f"{V2}/raw/{name}_{th}{suf}_raw.png")
                    for x, y, why in ([] if name in NO_BOLD_CHECK else check_bold.check_frame(cv.img)):
                        raise SystemExit(f"BOLD FAIL {name}_{th}{suf} x={x} y={y}: {why}")
        firsts = [(name, pages[0][1]) for name, pages in scr]
        rows.append([(f"{th} {n}", led(cv.img)) for n, cv in firsts])
        rows.append([(f"{th} {n} night 38", led(night(cv.img))) for n, cv in firsts])
    sh = sheet(rows, "display.theme: amber (default), green, white; each at day and night brightness (LED preview)")
    sh.resize((sh.size[0] // 3, sh.size[1] // 3), Image.LANCZOS).save(f"{V2}/compare/themes.png")

def icon_sheet():
    cv = Canvas(80, 44)
    for i, k in enumerate(ICON_KINDS): icon(cv, k, 1 + (i % 5) * 16, 1 + (i // 5) * 12)
    for i, (f, wx) in enumerate(((0.0, True), (0.12, True), (0.5, True), (0.8, True), (1.0, True), (0.8, False), (0.5, False), (0.12, False))):
        moon_disc(cv, 0 + i * 10, 26, f, wx, 9) if False else moon_disc(cv, 1 + (i % 5) * 16, 26, f, wx, 14) if i < 5 else None
    return led(cv.img)

def main():
    phase4_fit_tests()                  # before anything is deleted: a failing fit leaves the old mockups in place
    phase5_fit_tests()
    for sub in ("raw", "led", "compare"):
        os.makedirs(os.path.join(V2, sub), exist_ok=True)
        for f in os.listdir(os.path.join(V2, sub)): os.remove(os.path.join(V2, sub, f))
    overall = []; bad = 0; p4 = []
    for name, pages, old, note in all_screens():
        by = {s: (cv, ms) for s, cv, ms in pages}
        for suf, cv, ms in pages:
            cv.img.save(f"{V2}/raw/{name}{suf}_raw.png"); led(cv.img).save(f"{V2}/led/{name}{suf}.png")
            if name not in NO_BOLD_CHECK:
                for x, y, why in check_bold.check_frame(cv.img):
                    bad += 1; print(f"BOLD FAIL {name}{suf} x={x} y={y}: {why}")
        if len(pages) > 1:
            order = GIF_ORDER.get(name, [s for s, _, _ in pages])
            durs = [by[s][1] or 1000 for s in order]
            save_gif(f"{V2}/raw/{name}.gif", [by[s][0].img for s in order], durs)
            save_gif(f"{V2}/led/{name}.gif", [led(by[s][0].img) for s in order], durs)
        show = [(s, cv) for s, cv, _ in pages if 'dim' not in s and s not in ('_f0', '_f1')]
        oldimg = (old().img if callable(old) else Image.open(f"{ASSETS}/raw/{old}_raw.png").convert("RGB")) if old else None
        old = old if isinstance(old, str) or not old else "S5"
        blank = Image.new("RGB", (PW, PH), BG)
        r1 = [("v1 (today)", led(oldimg) if oldimg else blank)] + [(f"v2 {name}{s or ''}", led(cv.img)) for s, cv in show]
        r2 = [("v1 squint", squint(oldimg) if oldimg else blank)] + [(f"v2 squint", squint(cv.img)) for s, cv in show]
        sheet([r1, r2], f"{name}: old vs new" + (f"  ({note})" if note else "")).save(f"{V2}/compare/{name}.png")
        if name in PHASE4:
            p4.append([(f"{name}{s}", led(cv.img)) for s, cv, _ in pages if s in ('', '_p2', '_dim')][:3])
        overall.append([(f"v1 {old or '-'}", led(oldimg) if oldimg else blank)] + [(f"v2 {name}{s or ''}" + (f" ({note})" if note and not s else ""), led(cv.img)) for s, cv in show[:2]])
    sh = sheet(overall, "W2MXL Shack Board: v1 (left) vs v2 (right; second page where a screen pages)")
    sh.resize((sh.size[0] // 2, sh.size[1] // 2), Image.LANCZOS).save(f"{V2}/compare/overall.png")
    sh = sheet(p4, "Phase 4 screens: page 1, page 2 or the dim half of the alert pulse (LED preview)")
    sh.resize((sh.size[0] // 2, sh.size[1] // 2), Image.LANCZOS).save(f"{V2}/compare/phase4.png")
    themes()
    icon_sheet().save(f"{V2}/led/icons.png")
    font_sheet().save(f"{ASSETS}/led/font_sheet.png")
    print(f"v2 mockups written to {V2}; bold check: {'OK' if not bad else str(bad) + ' violations'}")
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
