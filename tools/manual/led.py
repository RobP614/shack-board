#!/usr/bin/env python3
"""LED-dot pictures of the board's screens for the manual.

Source: firmware/webdev/frames.json, the frames the firmware itself draws (written by `make frames` in
firmware/sim), so the manual shows what the panel shows. Each 64x32 RGB565 frame becomes a 640x320 PNG with one
round dot per LED, like the live preview on the setup page. Standard library only (no Pillow).

usage: led.py OUT_DIR [NAME ...]     no names = every frame named in docs/manual/manual.html (img/board/NAME.png)
       led.py OUT_DIR --hero NAME    write only NAME-hero.png, the same picture at 40 pixels per LED, for print at large
                                     size (the cover). Nothing else in OUT_DIR is written or removed.

A name that begins "v2_" is not in frames.json: it is the golden picture assets/mockups/v2/raw/<rest>_raw.png (a true
64x32 PNG, for example v2_pota_green for the POTA screen with Text color set to Green).
"""
import base64, json, pathlib, re, struct, sys, zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
FRAMES = ROOT / "firmware" / "webdev" / "frames.json"
MANUAL = ROOT / "docs" / "manual" / "manual.html"

W, H, S = 64, 32, 10          # LEDs across, LEDs down, pixels per LED
HERO_S = 40                   # pixels per LED of a --hero picture (2560x1280)
BG = (0, 0, 0)                # panel face
OFF = (20, 20, 20)            # an unlit LED: just visible, so the grid reads on paper
SS = 4                        # supersampling per pixel for the dot edge


def dot_mask(s):
    """Coverage (0..1) of a dot of radius 0.42 cell in each of the s x s pixels of a cell."""
    r2 = (s * 0.42) ** 2
    c = s / 2.0
    mask = []
    for y in range(s):
        row = []
        for x in range(s):
            hit = 0
            for sy in range(SS):
                for sx in range(SS):
                    px = x + (sx + 0.5) / SS - c
                    py = y + (sy + 0.5) / SS - c
                    if px * px + py * py <= r2:
                        hit += 1
            row.append(hit / float(SS * SS))
        mask.append(row)
    return mask


def rgb565(buf, i):
    v = buf[i] | (buf[i + 1] << 8)
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))


def png(path, width, height, rows):
    raw = b"".join(b"\x00" + bytes(r) for r in rows)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def read_png(path):
    """Pixels of an 8-bit RGB or RGBA, non-interlaced PNG as an RGB565 little-endian byte string (as frames.json holds)."""
    data = pathlib.Path(path).read_bytes()
    pos, idat, ihdr = 8, b"", None
    while pos < len(data):
        n, tag = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if tag == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif tag == b"IDAT":
            idat += body
        pos += 12 + n
    w, h, depth, ctype, _, _, interlace = ihdr
    if (w, h) != (W, H) or depth != 8 or ctype not in (2, 6) or interlace:
        sys.exit("led.py: %s is not a 64x32 8-bit RGB PNG" % path)
    bpp = 3 if ctype == 2 else 4
    raw, stride = zlib.decompress(idat), w * bpp
    out, prev = bytearray(), bytearray(stride)
    for y in range(h):
        ft, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if ft == 1:
                line[i] = (line[i] + a) & 255
            elif ft == 2:
                line[i] = (line[i] + b) & 255
            elif ft == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif ft == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        for x in range(w):
            r, g, bl = line[x * bpp], line[x * bpp + 1], line[x * bpp + 2]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (bl >> 3)
            out += bytes((v & 255, v >> 8))
        prev = line
    return bytes(out)


def render(frame_bytes, path, s=S):
    mask = dot_mask(s)
    rows = []
    for y in range(H):
        colors = []
        for x in range(W):
            c = rgb565(frame_bytes, (y * W + x) * 2)
            colors.append(OFF if sum(c) < 6 else c)
        for py in range(s):
            m = mask[py]
            row = bytearray()
            for x in range(W):
                c = colors[x]
                for px in range(s):
                    a = m[px]
                    row += bytes((int(BG[0] + (c[0] - BG[0]) * a + 0.5), int(BG[1] + (c[1] - BG[1]) * a + 0.5),
                                  int(BG[2] + (c[2] - BG[2]) * a + 0.5)))
            rows.append(row)
    png(path, W * s, H * s, rows)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    frames = {f["name"]: base64.b64decode(f["rgb565"]) for f in json.loads(FRAMES.read_text())["frames"]}
    names = sys.argv[2:]
    if names[:1] == ["--hero"]:
        if len(names) != 2 or names[1] not in frames:
            sys.exit("led.py: --hero needs one frame name from frames.json")
        render(frames[names[1]], out / (names[1] + "-hero.png"), HERO_S)
        print("led.py: wrote %s-hero.png to %s" % (names[1], out))
        return
    if not names:
        names = sorted(set(re.findall(r"img/board/([a-z0-9_]+)\.png", MANUAL.read_text())))
    for n in names:
        if n.startswith("v2_") and n not in frames:
            frames[n] = read_png(ROOT / "assets" / "mockups" / "v2" / "raw" / (n[3:] + "_raw.png"))
    missing = [n for n in names if n not in frames]
    if missing:
        sys.exit("led.py: no such frame in frames.json: " + ", ".join(missing))
    for old in out.glob("*.png"):          # the folder holds exactly what the manual uses
        if old.stem not in names:
            old.unlink()
    for n in names:
        render(frames[n], out / (n + ".png"))
    print("led.py: wrote %d board pictures to %s" % (len(names), out))


if __name__ == "__main__":
    main()
