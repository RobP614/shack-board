"""Bold-style check (docs/LEGIBILITY.md rule 2), copied from the Bills Board: no single-pixel lit shapes.
 1. isolated pixel: lit pixel with no lit 4-neighbour of a similar color
 2. thin line: a horizontal (vertical) run of >= 3 lit pixels where no pixel has a similar
    neighbour above/below (left/right), i.e. a 1-px-thick line. (Runs of 2 are glyph chamfers.)
Checks every PNG / GIF frame in assets/mockups/v2/raw (or the directory given), except the opt-in compact
screens and the test card. Exit status 1 and a listing (file, frame, x,y) on any violation.
    tools/.venv/bin/python tools/mockups/check_bold.py [dir]"""
import glob, os, sys
from PIL import Image, ImageSequence

RAW = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "mockups", "v2", "raw"))
SKIP = ("decodes_compact", "testcard")
SIM = 60          # max per-channel difference counted as "similar color"
MIN_RUN = 3
W, H = 64, 32


LIT_MIN = 120     # dimmer pixels (35% header bars, dark timeout blocks) are background, not shapes
FIELD_MIN = 60    # same-color connected area at least this big = a flat field (bar / full-screen fill)


def lit(c):
    return max(c) >= LIT_MIN


def sim(a, b):
    return lit(b) and max(abs(a[i] - b[i]) for i in range(3)) <= SIM


def check_frame(img):
    img = img.convert("RGB")
    px = img.load()
    bad = []

    # Flat fields (e.g. the red RED ZONE bar, full-screen flashes, stripes): their pixels are
    # background, so glyph counters / gaps inside them are not shapes. A field-colored pixel is
    # only ignored when it is part of the field or does not touch black (so stray pixels on black are still checked).
    seen = set()
    fields = set()
    members = set()
    for y0 in range(H):
        for x0 in range(W):
            if (x0, y0) in seen or not lit(px[x0, y0]):
                continue
            col, stack, area, comp = px[x0, y0], [(x0, y0)], 0, [(x0, y0)]
            seen.add((x0, y0))
            while stack:
                x, y = stack.pop()
                area += 1
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    n = (x + dx, y + dy)
                    if 0 <= n[0] < W and 0 <= n[1] < H and n not in seen and px[n] == col:
                        seen.add(n)
                        stack.append(n)
                        comp.append(n)
            if area >= FIELD_MIN:
                fields.add(col)
                members.update(comp)

    def background(x, y):
        if (x, y) in members:
            return True
        if px[x, y] not in fields:
            return False
        for yy in range(max(0, y - 1), min(H, y + 2)):
            for xx in range(max(0, x - 1), min(W, x + 2)):
                if max(px[xx, yy]) == 0:
                    return False
        return True

    def s(x, y, dx, dy):
        nx, ny = x + dx, y + dy
        return 0 <= nx < W and 0 <= ny < H and sim(px[x, y], px[nx, ny])

    def keep(x, y):
        return lit(px[x, y]) and not background(x, y)

    vert = [[False] * W for _ in range(H)]   # has similar neighbour above/below
    horz = [[False] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            if not lit(px[x, y]) or background(x, y):
                continue
            v = s(x, y, 0, -1) or s(x, y, 0, 1)
            h = s(x, y, -1, 0) or s(x, y, 1, 0)
            vert[y][x], horz[y][x] = v, h
            if not v and not h:
                bad.append((x, y, "isolated pixel"))
    for y in range(H):                       # horizontal 1-px-thick runs
        x = 0
        while x < W:
            if keep(x, y) and not vert[y][x] and horz[y][x]:
                x0 = x
                while x < W and keep(x, y) and not vert[y][x] and horz[y][x]:
                    x += 1
                if x - x0 >= MIN_RUN:
                    bad.append((x0, y, f"1-px horizontal line, {x - x0} long"))
            else:
                x += 1
    for x in range(W):                       # vertical 1-px-thick runs
        y = 0
        while y < H:
            if keep(x, y) and not horz[y][x] and vert[y][x]:
                y0 = y
                while y < H and keep(x, y) and not horz[y][x] and vert[y][x]:
                    y += 1
                if y - y0 >= MIN_RUN:
                    bad.append((x, y0, f"1-px vertical line, {y - y0} long"))
            else:
                y += 1
    return bad


def main():
    raw = sys.argv[1] if len(sys.argv) > 1 else RAW
    files = sorted(f for f in glob.glob(f"{raw}/*.png") + glob.glob(f"{raw}/*.gif") if not os.path.basename(f).startswith(SKIP))
    if not files:
        print("no files in", raw)
        return 1
    fails = 0
    nframes = 0
    for f in files:
        im = Image.open(f)
        for i, fr in enumerate(ImageSequence.Iterator(im)):
            nframes += 1
            assert fr.size == (W, H), f
            for x, y, why in check_frame(fr):
                fails += 1
                print(f"FAIL {os.path.basename(f)} frame {i} at x={x},y={y}: {why}")
    print(f"checked {len(files)} files, {nframes} frames: {'FAILED' if fails else 'OK'} ({fails} violations)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
