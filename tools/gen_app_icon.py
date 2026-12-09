#!/usr/bin/env python3
"""Generates the drawgui app icon: icons/app/drawgui.svg, drawgui-<N>.png, drawgui.ico.
Pure python (no PIL). The SVG is the source of truth; the rasteriser below draws the same
shapes (rounded rects) with 4x4 supersampling. Usage: gen_app_icon.py [--check]"""
import struct, sys, zlib
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "icons/app"
SIZES = [16, 24, 32, 48, 64, 128, 256]
# (x, y, w, h, r, rgba) in a 256x256 box, painted in order
BLUE, WHITE = (0x2B, 0x6C, 0xE6, 255), (255, 255, 255, 255)
SHAPES = [
    (8, 8, 240, 240, 52, BLUE),        # tile
    (40, 52, 176, 152, 18, WHITE),     # window
    (40, 52, 176, 36, 18, (0x1B, 0x3F, 0x99, 255)),  # title bar (top corners round, see below)
    (60, 108, 60, 40, 8, BLUE),        # grid cells
    (136, 108, 60, 40, 8, BLUE),
    (60, 158, 60, 30, 8, BLUE),
    (136, 158, 60, 30, 8, (0x7A, 0xA5, 0xF2, 255)),
]

def svg():
    o = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="256" height="256">']
    for x, y, w, h, r, c in SHAPES:
        o.append(f'  <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="#{c[0]:02X}{c[1]:02X}{c[2]:02X}"/>')
    o.append('</svg>')
    return "\n".join(o) + "\n"

def inside(px, py, s):
    x, y, w, h, r, _ = s
    if not (x <= px < x + w and y <= py < y + h):
        return False
    cx = min(max(px, x + r), x + w - r)
    cy = min(max(py, y + r), y + h - r)
    return (px - cx) ** 2 + (py - cy) ** 2 <= r * r

def render(n):
    ss = 4
    rows = []
    k = 256.0 / (n * ss)
    for j in range(n):
        row = bytearray([0])
        for i in range(n):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sj in range(ss):
                for si in range(ss):
                    px, py = (i * ss + si + .5) * k, (j * ss + sj + .5) * k
                    col = (0, 0, 0, 0)
                    for s in SHAPES:
                        if inside(px, py, s):
                            a = s[5][3] / 255.0
                            col = tuple(s[5][t] * a + col[t] * (1 - a) for t in range(3)) + (a + col[3] * (1 - a),)
                    # col rgb is premultiplied-ish accumulate
                    for t in range(4):
                        acc[t] += col[t] if t < 3 else col[3] * 255
            cnt = ss * ss
            a = acc[3] / cnt
            if a > 0:
                rgb = [min(255, int(acc[t] / cnt / (a / 255.0) + .5)) for t in range(3)]
            else:
                rgb = [0, 0, 0]
            row += bytes(rgb + [int(a + .5)])
        rows.append(bytes(row))
    return rows

def png(n):
    raw = b"".join(render(n))
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

def ico(pngs):
    head = struct.pack("<HHH", 0, 1, len(pngs))
    off = 6 + 16 * len(pngs)
    ent, data = b"", b""
    for n, p in pngs:
        ent += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(p), off + len(data))
        data += p
    return head + ent + data

def main():
    files = {"drawgui.svg": svg().encode()}
    pngs = [(n, png(n)) for n in SIZES]
    for n, p in pngs:
        if n in (16, 32, 48, 64, 128, 256):
            files[f"drawgui-{n}.png"] = p
    files["drawgui.ico"] = ico(pngs)
    bad = 0
    for name, data in files.items():
        f = OUT / name
        if "--check" in sys.argv:
            if not f.exists() or f.read_bytes() != data:
                print("out of date:", f); bad = 1
        else:
            OUT.mkdir(parents=True, exist_ok=True); f.write_bytes(data)
    return bad

sys.exit(main())
