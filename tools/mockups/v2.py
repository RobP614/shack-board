"""v2 mockups: every screen redrawn under docs/LEGIBILITY.md (bold B8 / B12 / B16, pictogram icons, paging).

    tools/.venv/bin/python tools/mockups/v2.py

writes
    assets/mockups/v2/raw/<screen>[_p2]_raw.png   true 64x32 frames (1 px = 1 LED), one per page
    assets/mockups/v2/raw/<screen>.gif            pages / flash states in sequence
    assets/mockups/v2/led/<screen>[_p2].png       10x LED-dot previews, plus <screen>.gif
    assets/mockups/v2/compare/<screen>.png        old vs new, sharp and "squint" (defocus) rows
    assets/mockups/v2/compare/overall.png         every screen, old | new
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
def clock(call="W2MXL", big="21:34", label="UTC", local="4:34 PM EST", primary=AMB):
    cv = Canvas(); bar(cv); ctext(cv, call, ROW[0], primary)
    w = tw(big, B12) + 3 + tw(label); x = (W - w) // 2
    x = cv.text(big, x, VAL_Y, WHT, B12) + 2
    cv.text(label, x, VAL_Y + 4, TEAL)
    ctext(cv, local, SUB_Y, GRY)
    return [('', cv, 0)]

def clock_big(big="21:34", label="UTC", local="4:34P"):
    """Option: the time as large as the panel allows (B16). Costs the callsign header."""
    cv = Canvas(); ctext(cv, big, 2, WHT, B16, spacing=2)
    cv.text(label, 2, 23, TEAL); rtext(cv, local, 61, 23, GRY)
    return [('', cv, 0)]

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

def weather_now(kind='rain', temp='34', unit='F', wind='WNW 12 MPH', rh='HUMID 71%'):
    """Temperature in B16 when it fits 23 px (two digits), else B12 (three digits, minus sign); the degree + unit
    are dropped when the number and unit together would be wider than the 34 px right of the icon."""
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
def forecast(days=(("MON", "38", "27", 'clear'), ("TUE", "33", "22", 'cloudy'), ("WED", "41", "30", 'rain'))):
    """One row per day: day (grey), icon, high (white, right edge x48), low (teal, right edge x62). A high wider than
    12 px ("-12", "100") would touch the icon: that row drops its icon (the temperatures matter more)."""
    cv = Canvas()
    for i, (d, hi, lo, k) in enumerate(days):
        y = 1 + i * 11
        cv.text(d, 1, y, GRY)
        if FC_HI_R + 1 - tw(hi) >= FC_ICON_X + 14 + 1: icon(cv, k, FC_ICON_X, y - 1)
        rtext(cv, hi, FC_HI_R, y, WHT)
        rtext(cv, lo, FC_LO_R, y, TEAL)
    return [('', cv, 0)]

def sun_moon(rise='7:15A', set_='4:33P', gray='3:50P', frac=0.27, waxing=True, south=False, pct=None, word=None):
    cv = Canvas()
    for y, lab, col, val in ((ROW[0], "RISE", YEL, rise), (ROW[1], "SET", AMB, set_), (ROW[2], "GRAY", TEAL, gray)):
        cv.text(lab, 1, y, col); rtext(cv, val, 62, y, WHT)
    cv2 = Canvas(); bar(cv2); ctext(cv2, "MOON", ROW[0], MOON)
    moon_disc(cv2, 3, 12, frac, waxing, 18, south)
    pc = pct or f"{round(frac * 100)}%"
    cv2.text(pc, 26 + (36 - tw(pc)) // 2, 12, WHT)
    w = word or ("WAXING" if waxing else "WANING")
    cv2.text(w, 24 + (39 - tw(w)) // 2, 23, GRY)
    return [('', cv, 5000), ('_p2', cv2, 4000)]

def night_sky(go=True, cloud="CLOUD 12%", cloud_col=GRN, dark="DARK 6:52P", moon="MOON 27%", aurora="AURORA LOW",
              aurora_col=GRY):
    """go: True (green bar), False (red bar) or None = no cloud data (dark grey bar, IMAGING ?; never GO)."""
    pages = []
    for suf, l1, c1, l2, c2 in (('', cloud, cloud_col, dark, WHT), ('_p2', moon, WHT, aurora, aurora_col)):
        cv = Canvas(); bar(cv, DGRY if go is None else GRN35 if go else RED35)
        ctext(cv, "IMAGING ?" if go is None else "IMAGING GO" if go else "NO IMAGING", ROW[0], WHT)
        ctext(cv, l1, ROW[1], c1); ctext(cv, l2, ROW[2], c2)
        pages.append((suf, cv, 4000))
    return pages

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
def onair(freq="14.074", mode="FT8", band="20M"):
    """ON AIR at 2x on red; the bottom row is "14.074 FT8 20M" (owner decision 5), which is 75 px in B8 and does not
    fit 62. So the frequency stays put and the word beside it pages: mode (green) on page 1, band (teal) on page 2,
    4 s each. The banner pulses on page 1 for the first transmit cycle only (rule 10). ON AIR holds for the whole QSO
    (2026-12-08 owner decision): between his transmissions (receiving, Enable TX on) the banner is a steady 35 % red,
    both pages (_rx, _rx_p2); full red only while he is actually transmitting. The banner text keeps at least
    1 px from every panel edge (asserted below)."""
    pages = []
    for suf, word, wc, on in (('', mode, GRN, True), ('_dim', mode, GRN, False), ('_p2', band, TEAL, True),
                              ('_rx', mode, GRN, False), ('_rx_p2', band, TEAL, False)):
        cv = Canvas(); cv.rect(*ONAIR_BANNER, RED if on else RED35)
        ctext(cv, "ON AIR", 2, WHT, B8, scale=2)
        spread(cv, [(freq, AMB), (word, wc)], 23, 4, 59)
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
def decodes_compact(head="FT8 20M", tx=False, lines=COMPACT_LINES):
    """Opt-in compact view (wsjtx.compactDecodes): the v1 layout, 4 lines of full message text in S5, newest at the
    bottom, single-pixel strokes. RX (green) or TX (red) in the bar. As in v1 the lines use the full 64 px (rule 3:
    the opt-in screen is exempt from the bold and edge rules); a longer message drops whole words from the end."""
    cv = Canvas(); cv.rect(0, 0, 63, 6, NAVY); cv.text(head, 1, 1, AMB, S5)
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

def pota(ref="US-1234", call="N1ABC", st="NY", freq="14.062", mode="CW"):
    pages = []
    for suf, mid, mc in (('', call, WHT), ('_p2', ref, GRN)):
        cv = Canvas(); bar(cv, GRN35); cv.text("POTA", 1, ROW[0], WHT); rtext(cv, st, 62, ROW[0], WHT)
        ctext(cv, mid, ROW[1], mc)
        spread(cv, [(freq, AMB), (mode, WHT)], ROW[2], 4, 59)
        pages.append((suf, cv, 3000))
    return pages

def logbook(total="9,842", togo="158 TO 10K", cfm="5,544 CFM", frac=0.9842):
    pages = []
    for suf, line, col in (('', togo, GRN), ('_p2', cfm, GRY)):
        cv = Canvas()
        w = tw(total, B12) + 3 + tw("QSOS"); x = (W - w) // 2
        x = cv.text(total, x, 1, WHT, B12) + 2
        cv.text("QSOS", x, 5, AMB)
        ctext(cv, line, 16, col)
        cv.rect(2, 27, 61, 30, DGRY); cv.rect(2, 27, 2 + int(59 * frac), 30, GRN)
        pages.append((suf, cv, 4000))
    return pages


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
        ('pota', pota(), 'pota', ''),
        ('testcard', testcard(), None, 'hardware test card: B8 / F5 / S5 / F3, color words, confusable glyphs'),
        ('logbook', logbook(), 'logbook', ''),
        ('wifi_setup', wifi_setup(), _old_wifi, 'system: WiFi setup portal open'),
        ('no_wifi', no_wifi(), None, 'system: new, WiFi down (4 s a minute)'),
        ('safe_mode', safe_mode(), _old_safe, 'system'),
        ('updating', updating(), _old_updating, 'system: OTA download'),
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

def icon_sheet():
    cv = Canvas(80, 44)
    for i, k in enumerate(ICON_KINDS): icon(cv, k, 1 + (i % 5) * 16, 1 + (i // 5) * 12)
    for i, (f, wx) in enumerate(((0.0, True), (0.12, True), (0.5, True), (0.8, True), (1.0, True), (0.8, False), (0.5, False), (0.12, False))):
        moon_disc(cv, 0 + i * 10, 26, f, wx, 9) if False else moon_disc(cv, 1 + (i % 5) * 16, 26, f, wx, 14) if i < 5 else None
    return led(cv.img)

def main():
    for sub in ("raw", "led", "compare"):
        os.makedirs(os.path.join(V2, sub), exist_ok=True)
        for f in os.listdir(os.path.join(V2, sub)): os.remove(os.path.join(V2, sub, f))
    overall = []; bad = 0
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
        overall.append([(f"v1 {old or '-'}", led(oldimg) if oldimg else blank)] + [(f"v2 {name}{s or ''}" + (f" ({note})" if note and not s else ""), led(cv.img)) for s, cv in show[:2]])
    sh = sheet(overall, "W2MXL Shack Board: v1 (left) vs v2 (right; second page where a screen pages)")
    sh.resize((sh.size[0] // 2, sh.size[1] // 2), Image.LANCZOS).save(f"{V2}/compare/overall.png")
    icon_sheet().save(f"{V2}/led/icons.png")
    font_sheet().save(f"{ASSETS}/led/font_sheet.png")
    print(f"v2 mockups written to {V2}; bold check: {'OK' if not bad else str(bad) + ' violations'}")
    return 1 if bad else 0

if __name__ == "__main__":
    sys.exit(main())
