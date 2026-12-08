"""Render pixel-exact 64x32 mockups of the Bills scoreboard.
Outputs (in ./out):
  raw/<name>.png      true 64x32 frames (1 px = 1 LED)
  led/<name>.png|gif  10x LED-dot previews for viewing
"""
import os, random, math
from PIL import Image, ImageDraw
from fonts import F3, F5

W, H = 64, 32
OUT = os.path.join(os.path.dirname(__file__), "out")
os.makedirs(f"{OUT}/raw", exist_ok=True)
os.makedirs(f"{OUT}/led", exist_ok=True)

# LED-tuned colors (deep brand colors look muddy on HUB75 panels)
BLK = (0, 0, 0)
BLUE = (0, 72, 235)
DBLUE = (0, 28, 110)
RED = (235, 20, 45)
DRED = (100, 6, 18)
WHT = (235, 235, 235)
YEL = (255, 205, 0)
AMB = (255, 130, 0)
GRY = (150, 150, 150)
DGRY = (45, 45, 45)
GRN = (0, 200, 60)
BRN = (190, 85, 15)
OPP = (200, 16, 46)      # opponent header (NE alternate color, from ESPN feed)
OPP_TXT = WHT


class Canvas:
    def __init__(self, bg=BLK):
        self.img = Image.new("RGB", (W, H), bg)
        self.px = self.img.load()

    def set(self, x, y, c):
        if 0 <= x < W and 0 <= y < H:
            self.px[x, y] = c

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, c)

    def text(self, s, x, y, c, font=F3, scale=1, spacing=1):
        for ch in s.upper():
            g = font.get(ch, font[' '])
            for gy, row in enumerate(g):
                for gx, b in enumerate(row):
                    if b == '#':
                        for sy in range(scale):
                            for sx in range(scale):
                                self.set(x + gx * scale + sx, y + gy * scale + sy, c)
            x += (len(g[0]) + spacing) * scale
        return x

    def copy(self):
        c = Canvas()
        c.img = self.img.copy()
        c.px = c.img.load()
        return c


def tw(s, font=F3, scale=1, spacing=1):
    w = sum((len(font.get(ch, font[' '])[0]) + spacing) for ch in s.upper())
    return (w - spacing) * scale


def ctext(cv, s, y, c, font=F3, scale=1, cx=W // 2):
    cv.text(s, cx - tw(s, font, scale) // 2, y, c, font, scale)


def rtext(cv, s, x_right, y, c, font=F3, scale=1):
    cv.text(s, x_right - tw(s, font, scale) + 1, y, c, font, scale)


def football(cv, x, y):
    """5x3 football with white laces."""
    for dx in range(1, 4):
        cv.set(x + dx, y, BRN); cv.set(x + dx, y + 2, BRN)
    cv.set(x, y + 1, BRN); cv.set(x + 4, y + 1, BRN)
    for dx in range(1, 4):
        cv.set(x + dx, y + 1, WHT)


# ---------------------------------------------------------------- screens
def live(bills=21, opp=17, opp_abbr="NE", q="Q3", clock="8:42",
         dd="2ND & 7", spot="NE 34", poss="BUF", to_b=2, to_o=3,
         redzone=False, blink_on=True):
    cv = Canvas()
    # header bars
    cv.rect(0, 0, 31, 6, BLUE)
    cv.rect(32, 0, 63, 6, OPP)
    cv.text("BUF", 2, 1, WHT)
    cv.text(opp_abbr, 34, 1, OPP_TXT)
    if poss == "BUF":
        football(cv, 25, 2)
    elif poss:
        football(cv, 57, 2)
    # big scores (3x5 font doubled -> 6x10)
    for val, cx, col in ((bills, 16, WHT), (opp, 48, WHT)):
        s = str(val)
        ctext(cv, s, 8, col, F3, 2, cx)
    # timeouts remaining as dots
    for i in range(3):
        cv.set(12 + i * 4, 19, YEL if i < to_b else DGRY)
        cv.set(44 + i * 4, 19, YEL if i < to_o else DGRY)
    # center divider
    for y in range(8, 18):
        cv.set(31, y, DGRY); cv.set(32, y, DGRY)
    # status lines
    cv.text(q, 1, 21, YEL)
    rtext(cv, clock, 62, 21, WHT)
    cv.text(dd, 1, 27, AMB)
    rtext(cv, spot, 62, 27, WHT)
    if redzone:
        for y in range(7, 20):
            cv.set(0, y, RED); cv.set(63, y, RED)
    if redzone and blink_on:
        for y in range(7, 20):
            cv.set(0, y, RED); cv.set(63, y, RED)
        cv.rect(0, 20, 63, 25, RED)
        ctext(cv, "RED ZONE", 21, WHT, cx=32)
    return cv


def next_game(day="SUN 12/6", time="4:25 PM", where="AT PATRIOTS", tv="CBS"):
    cv = Canvas()
    # red/blue striped title bar
    cv.rect(0, 0, 63, 6, BLUE)
    for x in range(0, 64):
        cv.set(x, 7, RED)
    ctext(cv, "NEXT GAME", 1, WHT)
    ctext(cv, day, 10, WHT, F5)
    ctext(cv, time, 19, YEL, F5)
    ctext(cv, where + " " + tv, 27, GRY)
    return cv


def gameday(countdown="2:14:05", opp_name="AT PATRIOTS"):
    cv = Canvas()
    cv.rect(0, 0, 63, 8, RED)
    ctext(cv, "GAME DAY!", 1, WHT, F5)
    ctext(cv, "KICKOFF IN", 11, GRY)
    ctext(cv, countdown, 17, YEL, F5)
    ctext(cv, opp_name, 26, WHT)
    return cv


def final(bills=31, opp=17, opp_abbr="NE", record="10-3", win=True):
    cv = Canvas()
    cv.rect(0, 0, 31, 6, BLUE)
    cv.rect(32, 0, 63, 6, OPP if not win else DRED)
    cv.text("BUF", 2, 1, WHT)
    cv.text(opp_abbr, 34, 1, WHT if not win else GRY)
    ctext(cv, str(bills), 9, WHT if win else GRY, F3, 2, 16)
    ctext(cv, str(opp), 9, GRY if win else WHT, F3, 2, 48)
    for y in range(9, 19):
        cv.set(31, y, DGRY); cv.set(32, y, DGRY)
    ctext(cv, "FINAL", 21, YEL)
    ctext(cv, ("W " if win else "L ") + record, 27, GRN if win else GRY)
    return cv


def halftime(bills=14, opp=10, opp_abbr="NE"):
    cv = live(bills, opp, opp_abbr, q="HALF", clock="", dd="", spot="", poss=None)
    cv.rect(0, 21, 63, 31, BLK)
    ctext(cv, "HALFTIME", 24, YEL)
    return cv


def wifi_setup():
    cv = Canvas()
    cv.rect(0, 0, 63, 6, BLUE)
    ctext(cv, "WIFI SETUP", 1, WHT)
    ctext(cv, "ON PHONE JOIN", 9, GRY)
    ctext(cv, "BILLS-BOARD", 15, YEL)
    ctext(cv, "SETUP PAGE", 21, GRY)
    ctext(cv, "OPENS BY ITSELF", 27, GRY)
    return cv


def no_wifi():
    cv = Canvas()
    ctext(cv, "NO INTERNET", 4, AMB)
    ctext(cv, "RECONNECTING", 12, GRY)
    for i in range(3):
        cv.rect(26 + i * 5, 20, 27 + i * 5, 21, BLUE if i < 2 else DGRY)
    ctext(cv, "HOLD BTN = RESET", 26, DGRY)
    return cv


# ------------------------------------------------------------- animations
def stripes(phase, w=4):
    cv = Canvas()
    for y in range(H):
        for x in range(W):
            band = ((x + y + phase) // w) % 2
            cv.set(x, y, RED if band else BLUE)
    return cv


def confetti(cv, n, seed):
    rnd = random.Random(seed)
    for _ in range(n):
        cv.set(rnd.randrange(W), rnd.randrange(H), rnd.choice([RED, BLUE, WHT, YEL]))


def touchdown(score_from=(21, 17), score_to=(28, 17)):
    frames = []
    for i in range(10):                       # barber-pole sweep
        frames.append((stripes(i * 2), 70))
    for i in range(14):                       # TOUCH / DOWN! flashing
        cv = Canvas()
        confetti(cv, 14, i)
        a, b = (RED, BLUE) if (i // 2) % 2 == 0 else (BLUE, RED)
        cv.text("TOUCH", 2, 1, a, F5, 2)
        cv.text("DOWN!", 3, 17, b, F5, 2)
        frames.append((cv, 110))
    for i in range(6):                        # +6 BUF
        cv = Canvas()
        ctext(cv, "BILLS", 2, BLUE if i % 2 else RED, F5)
        ctext(cv, "+6", 12, YEL, F5, 2)
        frames.append((cv, 150))
    frames.append((live(*score_to, q="Q3", clock="8:42", dd="1ST & 10", spot="BUF 35",
                        poss="NE"), 1500))
    return frames


def field_goal():
    frames = []
    def posts(cv):
        cv.rect(31, 21, 32, 31, YEL)        # stanchion
        cv.rect(20, 20, 43, 21, YEL)        # crossbar
        cv.rect(20, 3, 21, 19, YEL)         # uprights
        cv.rect(42, 3, 43, 19, YEL)
    path = [(32, 31), (32, 27), (32, 23), (32, 19), (32, 15), (31, 11), (31, 8), (31, 5), (31, 3), (31, 1)]
    for i, (bx, by) in enumerate(path):
        cv = Canvas(); posts(cv)
        size = 2 if i < 4 else 1
        cv.rect(bx - size // 2 - 1, by, bx + size // 2, by + size - 1 if size > 1 else by, BRN)
        frames.append((cv, 80))
    for i in range(6):
        cv = Canvas(); posts(cv)
        if i % 2 == 0:
            cv.rect(20, 3, 21, 19, WHT); cv.rect(42, 3, 43, 19, WHT)
        frames.append((cv, 90))
    for i in range(8):
        cv = Canvas()
        confetti(cv, 8, 100 + i)
        ctext(cv, "IT'S GOOD!", 6, YEL if i % 2 else WHT, F5)
        ctext(cv, "+3", 16, BLUE if i % 2 else RED, F5, 2)
        frames.append((cv, 140))
    return frames


def takeaway(kind="INTERCEPTED"):
    frames = []
    for i in range(8):
        cv = Canvas(RED if i % 2 == 0 else BLUE)
        ctext(cv, "TURNOVER!", 7, WHT, F5)
        frames.append((cv, 120))
    for i in range(10):
        cv = Canvas()
        cv.rect(0, 0, 63, 12, BLUE)
        ctext(cv, "TURNOVER!", 3, WHT, F5)
        ctext(cv, kind, 16, YEL)
        ctext(cv, "BILLS BALL!", 24, RED if i % 2 else WHT)
        frames.append((cv, 150))
    return frames


def firework(cv, cx, cy, r, col):
    for k in range(10):
        ang = k * math.pi * 2 / 10
        cv.set(int(round(cx + math.cos(ang) * r)), int(round(cy + math.sin(ang) * r * 0.8)), col)
        if r > 2:
            cv.set(int(round(cx + math.cos(ang) * (r - 2))), int(round(cy + math.sin(ang) * (r - 2) * 0.8)), WHT)


def bills_win():
    frames = []
    bursts = [(12, 8, RED), (50, 10, BLUE), (32, 22, YEL), (10, 24, BLUE), (54, 24, RED)]
    for i in range(12):
        cv = Canvas()
        for j, (cx, cy, col) in enumerate(bursts):
            r = (i - j * 2)
            if 0 < r < 9:
                firework(cv, cx, cy, r, col)
        frames.append((cv, 80))
    for i in range(12):
        cv = Canvas()
        confetti(cv, 16, 200 + i)
        cv.text("BILLS", 3, 1, BLUE if i % 2 == 0 else RED, F5, 2)
        cv.text("WIN!", 9, 17, RED if i % 2 == 0 else BLUE, F5, 2)
        frames.append((cv, 130))
    frames.append((final(), 2000))
    return frames


def redzone_blink():
    return [(live(redzone=True, blink_on=True, dd="1ST & 10", spot="NE 12"), 700),
            (live(redzone=True, blink_on=False, dd="1ST & 10", spot="NE 12"), 1300)]


# ------------------------------------------------------------- exporters
CELL = 10


def led_preview(cv):
    big = Image.new("RGB", (W * CELL, H * CELL), (8, 8, 8))
    d = ImageDraw.Draw(big)
    for y in range(H):
        for x in range(W):
            c = cv.px[x, y]
            if c == BLK:
                c = (24, 24, 24)
            x0, y0 = x * CELL + 1, y * CELL + 1
            d.ellipse([x0, y0, x0 + CELL - 3, y0 + CELL - 3], fill=c)
    return big


def save_still(name, cv):
    cv.img.save(f"{OUT}/raw/{name}.png")
    led_preview(cv).save(f"{OUT}/led/{name}.png")


def save_anim(name, frames):
    raws = [f[0].img for f in frames]
    durs = [f[1] for f in frames]
    raws[0].save(f"{OUT}/raw/{name}.gif", save_all=True, append_images=raws[1:],
                 duration=durs, loop=0)
    leds = [led_preview(f[0]).convert("P", palette=Image.ADAPTIVE, colors=64) for f in frames]
    leds[0].save(f"{OUT}/led/{name}.gif", save_all=True, append_images=leds[1:],
                 duration=durs, loop=0, optimize=True)


if __name__ == "__main__":
    save_still("live", live())
    save_still("next_game", next_game())
    save_still("gameday", gameday())
    save_still("halftime", halftime())
    save_still("final_win", final())
    save_still("final_loss", final(17, 24, record="9-4", win=False))
    save_still("wifi_setup", wifi_setup())
    save_still("no_wifi", no_wifi())
    save_anim("touchdown", touchdown())
    save_anim("field_goal", field_goal())
    save_anim("takeaway", takeaway())
    save_anim("bills_win", bills_win())
    save_anim("redzone", redzone_blink())
    print("done")
