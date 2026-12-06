#!/usr/bin/env python3
"""Check src/icons_png.h: six 8-bit grayscale PNGs with valid structure.

Standard library only. Run from the repo root:  python3 tests/test_icons.py
"""
import os
import re
import struct
import sys
import unittest
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "src", "icons_png.h")

EXPECT = {
    "c20_72": (72, 36), "c25_72": (72, 36),
    "c20_64": (64, 32), "c25_64": (64, 32),
    "c20_68": (68, 36), "c25_68": (68, 36),
}
SIG = b"\x89PNG\r\n\x1a\n"


def parse_header(text):
    arrays, defines = {}, {}
    for m in re.finditer(
            r"static const uint8_t zfb_png_(\w+)\[(\d*)\]\s*=\s*\{([^}]*)\}",
            text):
        name, decl, body = m.group(1), m.group(2), m.group(3)
        data = bytes(int(v, 0) for v in re.findall(r"0x[0-9a-fA-F]+|\d+", body))
        if decl:
            assert int(decl) == len(data), name
        arrays[name] = data
    for m in re.finditer(r"#define\s+ZFB_PNG_(\w+)_BYTES\s+(\d+)u?", text):
        defines[m.group(1).lower()] = int(m.group(2))
    return arrays, defines


def chunks(png):
    assert png[:8] == SIG, "bad signature"
    pos, out = 8, []
    while pos < len(png):
        n, = struct.unpack(">I", png[pos:pos + 4])
        tag = png[pos + 4:pos + 8]
        data = png[pos + 8:pos + 8 + n]
        crc, = struct.unpack(">I", png[pos + 8 + n:pos + 12 + n])
        out.append((tag, data, crc))
        pos += 12 + n
    assert pos == len(png), "trailing bytes"
    return out


def unfilter(raw, w, h):
    rows, prev, pos = [], bytearray(w), 0
    for _ in range(h):
        ft = raw[pos]
        line = bytearray(raw[pos + 1:pos + 1 + w])
        pos += 1 + w
        for i in range(w):
            a = line[i - 1] if i else 0
            b = prev[i]
            c = prev[i - 1] if i else 0
            if ft == 0:
                p = 0
            elif ft == 1:
                p = a
            elif ft == 2:
                p = b
            elif ft == 3:
                p = (a + b) >> 1
            elif ft == 4:
                q = a + b - c
                pa, pb, pc = abs(q - a), abs(q - b), abs(q - c)
                p = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            else:
                raise AssertionError("bad filter %d" % ft)
            line[i] = (line[i] + p) & 0xFF
        rows.append(line)
        prev = line
    assert pos == len(raw), "IDAT size mismatch"
    return rows


class IconHeader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(HEADER) as f:
            cls.text = f.read()
        cls.arrays, cls.defines = parse_header(cls.text)

    def test_names_and_lengths(self):
        self.assertEqual(sorted(self.arrays), sorted(EXPECT))
        for n, data in self.arrays.items():
            self.assertEqual(self.defines.get(n), len(data), n)
        total = sum(map(len, self.arrays.values()))
        self.assertLess(total, 4096)
        m = re.search(r"#define\s+ZFB_PNG_TOTAL_BYTES\s+(\d+)", self.text)
        self.assertTrue(m and int(m.group(1)) == total)

    def test_releasable(self):
        self.assertNotIn("/Users/", self.text)
        for n, data in self.arrays.items():
            self.assertNotIn(b"/Users/", data, n)

    def test_pngs(self):
        for n, png in self.arrays.items():
            with self.subTest(icon=n):
                cs = chunks(png)
                self.assertEqual([c[0] for c in cs], [b"IHDR", b"IDAT", b"IEND"])
                for tag, data, crc in cs:
                    self.assertEqual(zlib.crc32(tag + data) & 0xFFFFFFFF, crc,
                                     tag)
                w, h, depth, ctype, comp, filt, lace = struct.unpack(
                    ">IIBBBBB", cs[0][1])
                self.assertEqual((w, h), EXPECT[n])
                self.assertEqual((depth, ctype, comp, filt, lace),
                                 (8, 0, 0, 0, 0))
                self.assertEqual(cs[2][1], b"")
                rows = unfilter(zlib.decompress(cs[1][1]), w, h)
                px = b"".join(rows)
                solid = sum(1 for v in px if v == 255)
                empty = sum(1 for v in px if v == 0)
                aa = len(px) - solid - empty
                # non-trivial: real ink, real background, some anti-aliasing
                self.assertGreater(solid, len(px) // 10)
                self.assertGreater(empty, len(px) // 4)
                self.assertGreater(aa, 20)
                # one blank row top and bottom of the glyph area
                self.assertEqual(max(rows[0]), 0)
                self.assertEqual(max(rows[-1]), 0)

    def test_variants_differ(self):
        for fam in ("72", "64", "68"):
            a, b = self.arrays["c20_" + fam], self.arrays["c25_" + fam]
            self.assertNotEqual(a, b, fam)


if __name__ == "__main__":
    unittest.main(verbosity=2)
