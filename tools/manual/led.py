#!/usr/bin/env python3
"""LED-dot pictures of the board's screens for the manual.

Source: firmware/webdev/frames.json, the frames the firmware itself draws (written by `make frames` in
firmware/sim), so the manual shows what the panel shows. Each 64x32 RGB565 frame becomes a 640x320 PNG with one
round dot per LED, like the live preview on the setup page. Standard library only (no Pillow).

usage: led.py OUT_DIR [NAME ...]     no names = every frame named in docs/manual/manual.html (img/board/NAME.png)
"""
import base64, json, pathlib, re, struct, sys, zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
FRAMES = ROOT / "firmware" / "webdev" / "frames.json"
MANUAL = ROOT / "docs" / "manual" / "manual.html"

W, H, S = 64, 32, 10          # LEDs across, LEDs down, pixels per LED
BG = (0, 0, 0)                # panel face
OFF = (20, 20, 20)            # an unlit LED: just visible, so the grid reads on paper
SS = 4                        # supersampling per pixel for the dot edge


def dot_mask():
    """Coverage (0..1) of a dot of radius 0.42 cell in each of the SxS pixels of a cell."""
    r2 = (S * 0.42) ** 2
    c = S / 2.0
    mask = []
    for y in range(S):
        row = []
        for x in range(S):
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


MASK = dot_mask()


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


def render(frame_bytes, path):
    rows = []
    for y in range(H):
        colors = []
        for x in range(W):
            c = rgb565(frame_bytes, (y * W + x) * 2)
            colors.append(OFF if sum(c) < 6 else c)
        for py in range(S):
            m = MASK[py]
            row = bytearray()
            for x in range(W):
                c = colors[x]
                for px in range(S):
                    a = m[px]
                    row += bytes((int(BG[0] + (c[0] - BG[0]) * a + 0.5), int(BG[1] + (c[1] - BG[1]) * a + 0.5),
                                  int(BG[2] + (c[2] - BG[2]) * a + 0.5)))
            rows.append(row)
    png(path, W * S, H * S, rows)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    frames = {f["name"]: base64.b64decode(f["rgb565"]) for f in json.loads(FRAMES.read_text())["frames"]}
    names = sys.argv[2:]
    if not names:
        names = sorted(set(re.findall(r"img/board/([a-z0-9_]+)\.png", MANUAL.read_text())))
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
