#!/usr/bin/env python3
"""The game's bitmap fonts for the languages without letters in its outline
fonts (fonts/ar, jp, ko, th, zh-Hans, zh-Hant/NotoSans_SIZE.font), read from
the user's install by the converter.

The file (big-endian, read off the data): "FONT", version, baseline, line
height, the glyph table (code, page, x, y, w, h, rise over the baseline, the
space before and after in 1/256 pixels) and the pages. A page: "TEX\\n", its
size, and an 8-bit picture packed with LZ11 (the public LZ77 type 0x11).

Usage: python3 tools/convert/subfont.py FILE.font [TEXT]  (ASCII art)
"""
import struct
import sys


def lz11(b):
    if b[0] != 0x11:
        raise ValueError("not LZ11 data")
    size, p, out = int.from_bytes(b[1:4], "little"), 4, bytearray()
    while len(out) < size:
        flags = b[p]
        p += 1
        for bit in range(8):
            if len(out) >= size:
                break
            if not flags & (0x80 >> bit):
                out.append(b[p])
                p += 1
                continue
            hi = b[p] >> 4
            if hi == 0:
                n = ((b[p] & 15) << 4 | b[p + 1] >> 4) + 0x11
                p += 1
            elif hi == 1:
                n = ((b[p] & 15) << 12 | b[p + 1] << 4 | b[p + 2] >> 4) + 0x111
                p += 2
            else:
                n = hi + 1
            d = ((b[p] & 15) << 8 | b[p + 1]) + 1
            p += 2
            if d >= n:
                out += out[-d:len(out) - d + n]
            else:
                for _ in range(n):
                    out.append(out[-d])
    return bytes(out)


class SubFont:
    def __init__(self, data):
        if data[:4] != b"FONT":
            raise ValueError("not a .font file")
        _, self.baseline, self.height, goff, n, gs, poff, pn = struct.unpack(">BBHIHHII", data[4:24])
        self.data = data
        self.at = [struct.unpack(">II", data[poff + i * 12:poff + i * 12 + 8]) for i in range(pn)]
        self.pages = {}
        self.glyphs = {}
        for i in range(n):
            c, page, x, y, w, h, rise, _, pre, post = struct.unpack(">IIHHBBbBhh", data[goff + i * gs:goff + i * gs + 20])
            self.glyphs[c] = (page, x, y, w, h, rise, pre / 256, post / 256)

    def page(self, i):
        if i not in self.pages:
            a, n = self.at[i]
            t = self.data[a:a + n]
            if t[:4] != b"TEX\n":
                raise ValueError("not a texture")
            w, h = struct.unpack(">HH", t[8:12])
            self.pages[i] = (w, h, lz11(t[32:]))
        return self.pages[i]

    def glyph(self, code):
        """(advance, first column, rise, rows of 0 to 255) or None"""
        g = self.glyphs.get(code)
        if not g:
            return None
        page, x, y, w, h, rise, pre, post = g
        rows = []
        if w and h:
            pw, _, px = self.page(page)
            rows = [px[(y + r) * pw + x:(y + r) * pw + x + w] for r in range(h)]
        return pre + w + post, pre, rise, rows


def main(argv):
    f = SubFont(open(argv[0], "rb").read())
    print("baseline", f.baseline, "height", f.height, "glyphs", len(f.glyphs))
    for ch in argv[1] if len(argv) > 1 else "":
        g = f.glyph(ord(ch))
        print(ch, g and g[:3])
        for row in g[3] if g else ():
            print("  " + "".join(" .:-=+*#%@"[v * 9 // 255] for v in row))


if __name__ == "__main__":
    main(sys.argv[1:])
