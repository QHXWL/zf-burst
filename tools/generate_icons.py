#!/usr/bin/env python3
"""Generate the C20 / C25 release-mode icons for zf-burst (src/icons_png.h).

The icons are drawn from scratch from the geometry below: no input images
are read. Each icon is an 8-bit grayscale PNG (colour type 0) holding only
IHDR, IDAT and IEND. The value is coverage (0 = empty, 255 = solid); the
camera UI uses it as an alpha mask and tints it.

Three families, each with a C20 and a C25 variant:

  72x36  menu-row glyph
  64x32  OSD / i-menu tile fill
  68x36  halo: a 2 px outline around the 64x32 fill (fill offset by 2,2)

Shapes are rasterised on an S x S sub-pixel grid and box-filtered down.

Usage:
  python3 tools/generate_icons.py              # writes src/icons_png.h
  python3 tools/generate_icons.py --png-dir D  # also writes the six PNGs to D
  python3 tools/generate_icons.py --check      # fail if the header is stale

Standard library only.
"""

import argparse
import math
import os
import struct
import sys
import zlib

SS = 16  # sub-pixel samples per pixel per axis

# ---------------------------------------------------------------------------
# Geometry. Units are pixels; rectangles are (x0, y0, x1, y1), end-exclusive.
# ---------------------------------------------------------------------------

# Stacked-frames symbol ("continuous" release mode): an outlined frame with
# two frames behind it, of which only the right and bottom edges show.
FRAMES = {
    72: {
        "front": (0, 2, 24, 22),
        "stroke": 4,
        "back": [(26, 8, 30, 28), (6, 24, 30, 28),
                 (32, 13, 36, 34), (11, 30, 36, 34)],
    },
    64: {
        "front": (0, 2, 20, 18),
        "stroke": 4,
        "back": [(22, 6, 26, 24), (4, 20, 26, 24),
                 (28, 12, 32, 30), (10, 26, 32, 30)],
    },
}

# Digits. Each digit lives in a cell (x0, y0, x1, y1); 'sw' is stroke width.
#
# '0': stadium ring; the stroke centre line is a vertical segment of the cell's
#      centre column with half-round ends.
# '2': a hook (arc about (cx, cy), radius r, from angle a0 clockwise to a1,
#      screen angles in degrees, 90 = up), a diagonal from the hook end to
#      (dx, dy), and a base bar.
# '5': top bar, left stem, and a bowl: top stroke from (bx0, ty) to the bowl
#      centre, quarter arc, straight right side, lower arc ending at angle a1.
DIGITS = {
    72: {
        "tens": (38, 2, 54, 34),
        "units": (56, 2, 72, 34),
        "sw": 4.0,
        "0": {"inset": 0.0, "ory": 9.625, "irx": 4.0, "iry": 7.125,
              "it": 4.0, "ib": 3.875},
        "2": {"cx": 45.5, "cy": 10.0, "rx": 5.625, "ry": 6.0, "cut": 48.125,
              "a1": -19.0, "qx": 49.25, "qy": 19.875, "dx": 40.875,
              "dy": 30.75, "bar_x1": 53.0, "sw": 4.0},
        "5": {"bar_x0": 57.0, "bar_x1": 71.0, "stem_w": 4.0, "stem_y1": 18.0,
              "a0": 123.0, "ty": 14.875, "cx": 63.0, "rx": 7.0, "ry": 8.125,
              "by": 32.0, "ry2": 8.5, "a1": -136.0, "sw": 4.0},
    },
    64: {
        "tens": (34, 2, 48, 30),
        "units": (50, 2, 64, 30),
        "sw": 4.0,
        "0": {"inset": 0.0, "ory": 8.375, "irx": 3.0, "iry": 4.75, "it": 3.5,
              "ib": 3.5},
        "2": {"cx": 40.75, "cy": 9.5, "rx": 5.625, "ry": 5.5, "cut": 44.375,
              "a1": 2.0, "qx": 42.375, "qy": 21.375, "dx": 36.375,
              "dy": 26.75, "bar_x1": 48.0, "sw": 4.0},
        "5": {"bar_x0": 51.0, "bar_x1": 63.0, "stem_w": 4.0,
              "stem_y1": 15.375, "a0": 104.0, "ty": 13.25, "cx": 56.0,
              "rx": 6.0, "ry": 7.25, "by": 28.0, "ry2": 7.875, "a1": -135.0,
              "sw": 4.0},
    },
}

HALO = 2  # halo width; the 68x36 canvas is the 64x32 one padded by HALO


# ---------------------------------------------------------------------------
# Rasteriser
# ---------------------------------------------------------------------------

class Canvas:
    """Binary sub-pixel mask of w x h pixels, SS x SS samples each."""

    def __init__(self, w, h, ox=0.0, oy=0.0, grow=0.0):
        self.w, self.h = w, h
        self.g = grow  # outset applied to every shape (halo construction)
        self.W, self.H = w * SS, h * SS
        self.ox, self.oy = ox, oy  # geometry offset in pixels
        self.rows = [bytearray(self.W) for _ in range(self.H)]

    def _span(self, x0, y0, x1, y1):
        """Sample index ranges whose centres may fall in a pixel-space box."""
        i0 = max(0, int(math.floor((x0 + self.ox) * SS - 0.5)))
        i1 = min(self.W, int(math.ceil((x1 + self.ox) * SS + 0.5)))
        j0 = max(0, int(math.floor((y0 + self.oy) * SS - 0.5)))
        j1 = min(self.H, int(math.ceil((y1 + self.oy) * SS + 0.5)))
        return i0, i1, j0, j1

    def _pt(self, i, j):
        return ((i + 0.5) / SS - self.ox, (j + 0.5) / SS - self.oy)

    def rect(self, x0, y0, x1, y1):
        g = self.g
        x0, y0, x1, y1 = x0 - g, y0 - g, x1 + g, y1 + g
        i0, i1, j0, j1 = self._span(x0, y0, x1, y1)
        for j in range(j0, j1):
            y = (j + 0.5) / SS - self.oy
            if not (y0 <= y < y1):
                continue
            row = self.rows[j]
            for i in range(i0, i1):
                x = (i + 0.5) / SS - self.ox
                if x0 <= x < x1:
                    row[i] = 1

    def frame(self, x0, y0, x1, y1, sw):
        self.rect(x0, y0, x1, y0 + sw)
        self.rect(x0, y1 - sw, x1, y1)
        self.rect(x0, y0, x0 + sw, y1)
        self.rect(x1 - sw, y0, x1, y1)

    def segment(self, p, q, hw, clip=None):
        """Stroke p-q, half width hw (+ outset), butt ends."""
        hw += self.g
        (px, py), (qx, qy) = p, q
        dx, dy = qx - px, qy - py
        ll = dx * dx + dy * dy
        if ll == 0:
            return
        i0, i1, j0, j1 = self._span(min(px, qx) - hw, min(py, qy) - hw,
                                    max(px, qx) + hw, max(py, qy) + hw)
        hw2 = hw * hw
        for j in range(j0, j1):
            y = (j + 0.5) / SS - self.oy
            row = self.rows[j]
            for i in range(i0, i1):
                x = (i + 0.5) / SS - self.ox
                if clip and clip[0] * x + clip[1] * y > clip[2] + self.g:
                    continue
                t = ((x - px) * dx + (y - py) * dy) / ll
                if 0.0 <= t <= 1.0:
                    ex, ey = x - px - t * dx, y - py - t * dy
                    if ex * ex + ey * ey <= hw2:
                        row[i] = 1

    def disc(self, c, r, clip=None):
        r += self.g
        cx, cy = c
        i0, i1, j0, j1 = self._span(cx - r, cy - r, cx + r, cy + r)
        r2 = r * r
        for j in range(j0, j1):
            y = (j + 0.5) / SS - self.oy
            row = self.rows[j]
            for i in range(i0, i1):
                x = (i + 0.5) / SS - self.ox
                if clip and clip[0] * x + clip[1] * y > clip[2] + self.g:
                    continue
                if (x - cx) ** 2 + (y - cy) ** 2 <= r2:
                    row[i] = 1

    def polyline(self, pts, hw, clip=None, cap0=True, cap1=True):
        """Stroke an open polyline: butt caps, round joins, optional half-plane
        terminal cut (nx*x + ny*y <= c, unit normal). With an outset, active
        butt ends move out by the outset too."""
        pts = [p for k, p in enumerate(pts) if k == 0 or p != pts[k - 1]]
        if self.g:
            def ext(a, b):
                d = math.hypot(a[0] - b[0], a[1] - b[1])
                return (a[0] + (a[0] - b[0]) * self.g / d,
                        a[1] + (a[1] - b[1]) * self.g / d)
            p0 = ext(pts[0], pts[1]) if cap0 else pts[0]
            p1 = ext(pts[-1], pts[-2]) if cap1 else pts[-1]
            pts = [p0] + pts[1:-1] + [p1]
        for a, b in zip(pts, pts[1:]):
            self.segment(a, b, hw, clip=clip)
        for p in pts[1:-1]:
            self.disc(p, hw, clip=clip)

    def ring(self, outer, inner):
        """Area inside stadium 'outer' but not inside stadium 'inner'.
        A stadium is (cx, ya, yb, rx, ry): the vertical segment (cx, ya)-(cx,
        yb) grown by an ellipse of radii rx, ry."""
        g = self.g
        cx, ya, yb, rx, ry = outer
        rx, ry = rx + g, ry + g
        outer = (cx, ya, yb, rx, ry)
        ix, ia, ib, irx, iry = inner
        inner = (ix, ia, ib, irx - g, iry - g) if min(irx, iry) > g else None
        i0, i1, j0, j1 = self._span(cx - rx, ya - ry, cx + rx, yb + ry)

        def inside(st, x, y):
            sx, sa, sb, srx, sry = st
            vy = 0.0 if sa <= y <= sb else (sa - y if y < sa else y - sb)
            return ((x - sx) / srx) ** 2 + (vy / sry) ** 2 <= 1.0

        for j in range(j0, j1):
            y = (j + 0.5) / SS - self.oy
            row = self.rows[j]
            for i in range(i0, i1):
                x = (i + 0.5) / SS - self.ox
                if inside(outer, x, y) and not (inner and inside(inner, x, y)):
                    row[i] = 1

    def minus(self, other):
        out = Canvas(self.w, self.h, self.ox, self.oy)
        for a, b, o in zip(self.rows, other.rows, out.rows):
            for i in range(self.W):
                o[i] = a[i] & (1 - b[i])
        return out

    def pixels(self):
        """Box-filter to 8-bit coverage, row-major list of bytearrays."""
        n = SS * SS
        out = []
        for y in range(self.h):
            acc = [0] * self.w
            for j in range(y * SS, (y + 1) * SS):
                row = self.rows[j]
                for x in range(self.w):
                    acc[x] += sum(row[x * SS:(x + 1) * SS])
            out.append(bytearray((255 * a + n // 2) // n for a in acc))
        return out


def arc_pts(cx, cy, rx, ry, a0, a1, step=2.0):
    """Points on an elliptical arc, screen angles in degrees (90 = up)."""
    n = max(2, int(abs(a1 - a0) / step) + 1)
    pts = []
    for k in range(n + 1):
        a = math.radians(a0 + (a1 - a0) * k / n)
        pts.append((cx + rx * math.cos(a), cy - ry * math.sin(a)))
    return pts


def draw_frames(c, fam):
    g = FRAMES[fam]
    c.frame(*g["front"], g["stroke"])
    for r in g["back"]:
        c.rect(*r)


def draw_digit(c, fam, ch, cell):
    g = DIGITS[fam]
    p = g[ch]
    sw = p.get("sw", g["sw"])
    hw = sw / 2.0
    x0, y0, x1, y1 = cell
    if ch == "0":
        cx = (x0 + x1) / 2.0
        orx = (x1 - x0) / 2.0 - p["inset"]
        ory, irx, iry = p["ory"], p["irx"], p["iry"]
        it, ib = y0 + p["it"], y1 - p["ib"]
        c.ring((cx, y0 + ory, y1 - ory, orx, ory),
               (cx, it + iry, ib - iry, irx, iry))
    elif ch == "2":
        s2 = math.sqrt(0.5)
        hook = arc_pts(p["cx"], p["cy"], p["rx"], p["ry"], 180.0, 90.0)
        rest = arc_pts(p["cx"], p["cy"], p["rx"], p["ry"], 90.0, p["a1"])
        ex, ey = rest[-1]
        for k in range(1, 9):  # quadratic Bezier to the foot of the diagonal
            t = k / 8.0
            rest.append(((1 - t) ** 2 * ex + 2 * t * (1 - t) * p["qx"] +
                         t * t * p["dx"],
                         (1 - t) ** 2 * ey + 2 * t * (1 - t) * p["qy"] +
                         t * t * p["dy"]))
        c.polyline(hook, hw, clip=(s2, s2, p["cut"] * s2), cap0=True, cap1=False)
        c.disc(hook[-1], hw)
        c.polyline(rest, hw, clip=(-1.0, 0.0, -x0), cap0=False, cap1=True)
        c.rect(x0, y1 - sw, p["bar_x1"], y1)
    elif ch == "5":
        c.rect(p["bar_x0"], y0, p["bar_x1"], y0 + sw)
        c.rect(p["bar_x0"], y0, p["bar_x0"] + p["stem_w"], p["stem_y1"])
        rx, cx = p["rx"], p["cx"]
        top, bot = p["ty"], p["by"]
        upper = arc_pts(cx, top + p["ry"], rx, p["ry"], p["a0"], 0.0)
        lower = arc_pts(cx, bot - p["ry2"], rx, p["ry2"], 0.0, p["a1"])
        c.polyline(upper, hw, clip=(-1.0, 0.0, -p["bar_x0"]),
                   cap0=False, cap1=False)
        c.disc(upper[-1], hw)
        c.polyline(lower, hw, clip=(-1.0, 0.0, -x0), cap0=False, cap1=True)
    else:
        raise ValueError(ch)


def fill_canvas(fam, digits, w=None, h=None, off=0.0, grow=0.0):
    w = w or fam
    h = h or fam // 2
    c = Canvas(w, h, off, off, grow)
    draw_frames(c, fam)
    g = DIGITS[fam]
    draw_digit(c, fam, digits[0], g["tens"])
    draw_digit(c, fam, digits[1], g["units"])
    return c


def render(name):
    """Return (w, h, rows) for icon name like 'c20_72'."""
    digits, fam = name[1:3], int(name.split("_")[1])
    if fam in (72, 64):
        c = fill_canvas(fam, digits)
    elif fam == 68:
        # halo = every shape of the fill outset by HALO, minus the fill
        fill = fill_canvas(64, digits, 68, 36, float(HALO))
        outset = fill_canvas(64, digits, 68, 36, float(HALO), float(HALO))
        c = outset.minus(fill)
    else:
        raise ValueError(name)
    return c.w, c.h, c.pixels()


# ---------------------------------------------------------------------------
# PNG writer (grayscale 8-bit, IHDR + IDAT + IEND)
# ---------------------------------------------------------------------------

def _chunk(tag, data):
    return (struct.pack(">I", len(data)) + tag + data +
            struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))


def _paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def _filter_row(ft, row, prev):
    out = bytearray([ft])
    for i, v in enumerate(row):
        a = row[i - 1] if i else 0
        b = prev[i]
        c = prev[i - 1] if i else 0
        pred = (0, a, b, (a + b) >> 1, _paeth(a, b, c))[ft]
        out.append((v - pred) & 0xFF)
    return out


def encode_png(w, h, rows):
    """Smallest of: one filter type for all rows (0..4), or per-row choice by
    minimum sum of absolute residuals."""
    best = None
    cands = []
    for ft in range(5):
        prev = bytearray(w)
        raw = bytearray()
        for r in rows:
            raw += _filter_row(ft, r, prev)
            prev = r
        cands.append(raw)
    prev = bytearray(w)
    raw = bytearray()
    for r in rows:
        opts = [_filter_row(ft, r, prev) for ft in range(5)]
        raw += min(opts, key=lambda o: sum(v if v < 128 else 256 - v
                                           for v in o[1:]))
        prev = r
    cands.append(raw)
    for raw in cands:
        z = zlib.compress(bytes(raw), 9)
        if best is None or len(z) < len(best):
            best = z
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", ihdr) +
            _chunk(b"IDAT", best) + _chunk(b"IEND", b""))


# ---------------------------------------------------------------------------
# Header
# ---------------------------------------------------------------------------

ICONS = ["c20_72", "c25_72", "c20_64", "c25_64", "c20_68", "c25_68"]
ROLES = {
    "72": "72x36 menu-row glyph",
    "64": "64x32 OSD / i-menu tile fill",
    "68": "68x36 halo, pairs with the 64x32 fill",
}


def build():
    return {n: encode_png(*render(n)) for n in ICONS}


def header_text(pngs):
    out = [
        "/* Generated by tools/generate_icons.py. Do not edit. */",
        "/* C20 / C25 release-mode icons: 8-bit grayscale PNG alpha masks,",
        "   drawn from the geometry in the generator (no source images). */",
        "#ifndef ZFB_ICONS_PNG_H",
        "#define ZFB_ICONS_PNG_H",
        "",
        "#include <stdint.h>",
        "",
    ]
    total = 0
    for n in ICONS:
        data = pngs[n]
        total += len(data)
        up = n.upper()
        out.append("/* %s %s */" % (n[:3].upper(), ROLES[n[-2:]]))
        out.append("#define ZFB_PNG_%s_BYTES %du" % (up, len(data)))
        out.append("static const uint8_t zfb_png_%s[%d] = {" % (n, len(data)))
        for k in range(0, len(data), 12):
            out.append("    " + ", ".join("0x%02x" % b
                                         for b in data[k:k + 12]) + ",")
        out.append("};")
        out.append("")
    out.append("#define ZFB_PNG_TOTAL_BYTES %du" % total)
    out.append("")
    out.append("#endif /* ZFB_ICONS_PNG_H */")
    return "\n".join(out) + "\n"


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-o", "--output",
                    default=os.path.join(root, "src", "icons_png.h"))
    ap.add_argument("--png-dir", help="also write the PNG files here")
    ap.add_argument("--check", action="store_true",
                    help="exit 1 if the header differs from a fresh build")
    args = ap.parse_args()

    pngs = build()
    text = header_text(pngs)
    if args.check:
        try:
            with open(args.output) as f:
                same = f.read() == text
        except OSError:
            same = False
        print("up to date" if same else "STALE: %s" % args.output)
        return 0 if same else 1
    with open(args.output, "w") as f:
        f.write(text)
    if args.png_dir:
        os.makedirs(args.png_dir, exist_ok=True)
        for n, data in pngs.items():
            with open(os.path.join(args.png_dir, n + ".png"), "wb") as f:
                f.write(data)
    for n in ICONS:
        print("%-7s %4d B" % (n, len(pngs[n])))
    print("total   %4d B -> %s" % (sum(map(len, pngs.values())),
                                   os.path.relpath(args.output)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
