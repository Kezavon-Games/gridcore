"""gridcore converter: a small TrueType reader and rasterizer (no dependency).

Reads the outline fonts of the user's install (fonts/*.ttf) and makes 1-bit
glyph bitmaps at a pixel size: a pixel is set when its centre is inside the
glyph outline (non-zero winding). The game's Justin fonts are pixel fonts
drawn on a grid, so at their own grid size this gives their exact pixels.
design notes section 8: the converter makes bitmap fonts; the engine does not
rasterize.

Usage: python3 tools/convert/ttf.py FONT.ttf SIZE TEXT   (prints the text as ASCII art)
"""
import struct
import sys


class Font:
    def __init__(self, data):
        self.d = data
        n = struct.unpack(">H", data[4:6])[0]
        self.t = {}
        for i in range(n):
            tag, _, off, ln = struct.unpack(">4sIII", data[12 + 16 * i:28 + 16 * i])
            self.t[tag.decode("latin-1")] = (off, ln)
        h = self.t["head"][0]
        self.upem = struct.unpack(">H", data[h + 18:h + 20])[0]
        self.long_loca = struct.unpack(">h", data[h + 50:h + 52])[0] == 1
        hh = self.t["hhea"][0]
        self.ascent, self.descent = struct.unpack(">hh", data[hh + 4:hh + 8])
        self.nhm = struct.unpack(">H", data[hh + 34:hh + 36])[0]
        self.cmap = self._cmap()

    def _cmap(self):
        base = self.t["cmap"][0]
        n = struct.unpack(">H", self.d[base + 2:base + 4])[0]
        out = {}
        for i in range(n):
            pid, eid, off = struct.unpack(">HHI", self.d[base + 4 + 8 * i:base + 12 + 8 * i])
            sub = base + off
            fmt = struct.unpack(">H", self.d[sub:sub + 2])[0]
            if fmt == 4 and not out:
                seg2 = struct.unpack(">H", self.d[sub + 6:sub + 8])[0]
                ends = struct.unpack(">%dH" % (seg2 // 2), self.d[sub + 14:sub + 14 + seg2])
                p = sub + 16 + seg2
                starts = struct.unpack(">%dH" % (seg2 // 2), self.d[p:p + seg2])
                deltas = struct.unpack(">%dh" % (seg2 // 2), self.d[p + seg2:p + 2 * seg2])
                ro_at = p + 2 * seg2
                ros = struct.unpack(">%dH" % (seg2 // 2), self.d[ro_at:ro_at + seg2])
                for k in range(seg2 // 2):
                    for c in range(starts[k], min(ends[k], 0x20CF) + 1):
                        if ros[k] == 0:
                            g = (c + deltas[k]) & 0xFFFF
                        else:
                            a = ro_at + 2 * k + ros[k] + 2 * (c - starts[k])
                            g = struct.unpack(">H", self.d[a:a + 2])[0]
                            g = (g + deltas[k]) & 0xFFFF if g else 0
                        out[c] = g
        return out

    def advance(self, g):
        h = self.t["hmtx"][0]
        k = min(g, self.nhm - 1)
        return struct.unpack(">H", self.d[h + 4 * k:h + 4 * k + 2])[0]

    def contours(self, g):
        lo = self.t["loca"][0]
        if self.long_loca:
            a, b = struct.unpack(">II", self.d[lo + 4 * g:lo + 4 * g + 8])
        else:
            a, b = (2 * v for v in struct.unpack(">HH", self.d[lo + 2 * g:lo + 2 * g + 4]))
        if a == b:
            return []
        p = self.t["glyf"][0] + a
        nc = struct.unpack(">h", self.d[p:p + 2])[0]
        if nc < 0:
            return self._composite(p)
        ends = struct.unpack(">%dH" % nc, self.d[p + 10:p + 10 + 2 * nc])
        npts = ends[-1] + 1
        q = p + 10 + 2 * nc
        ilen = struct.unpack(">H", self.d[q:q + 2])[0]
        q += 2 + ilen
        flags = []
        while len(flags) < npts:
            f = self.d[q]
            q += 1
            flags.append(f)
            if f & 8:
                r = self.d[q]
                q += 1
                flags += [f] * r
        xs, ys = [], []
        for coords, short, same in ((xs, 2, 16), (ys, 4, 32)):
            v = 0
            for f in flags:
                if f & short:
                    dv = self.d[q]
                    q += 1
                    v += dv if f & same else -dv
                elif not f & same:
                    v += struct.unpack(">h", self.d[q:q + 2])[0]
                    q += 2
                coords.append(v)
        out, s = [], 0
        for e in ends:
            out.append([(xs[i], ys[i], flags[i] & 1) for i in range(s, e + 1)])
            s = e + 1
        return out

    def _composite(self, p):
        q, out = p + 10, []
        while True:
            fl, gi = struct.unpack(">HH", self.d[q:q + 4])
            q += 4
            if fl & 1:
                dx, dy = struct.unpack(">hh", self.d[q:q + 4])
                q += 4
            else:
                dx, dy = struct.unpack(">bb", self.d[q:q + 2])
                q += 2
            q += 2 if fl & 8 else 4 if fl & 0x40 else 8 if fl & 0x80 else 0
            for c in self.contours(gi):
                out.append([(x + dx, y + dy, on) for x, y, on in c])
            if not fl & 0x20:
                return out


def _flatten(contour, steps=8):
    """Points of a closed quadratic contour as a polygon."""
    pts = contour
    n = len(pts)
    if n == 0:
        return []
    start = next((i for i in range(n) if pts[i][2]), None)
    if start is None:  # all off-curve: start at the midpoint of the first two
        a, b = pts[0], pts[1 % n]
        pts = [((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, 1)] + pts[1:] + pts[:1]
        start, n = 0, len(pts)
    seq = pts[start:] + pts[:start]
    poly = [(seq[0][0], seq[0][1])]
    i, cur = 1, seq[0]
    while i <= n:
        p = seq[i % n]
        if p[2]:
            poly.append((p[0], p[1]))
            cur = p
            i += 1
            continue
        nxt = seq[(i + 1) % n]
        end = nxt if nxt[2] else ((p[0] + nxt[0]) / 2, (p[1] + nxt[1]) / 2, 1)
        for k in range(1, steps + 1):
            t = k / steps
            x = (1 - t) ** 2 * cur[0] + 2 * (1 - t) * t * p[0] + t * t * end[0]
            y = (1 - t) ** 2 * cur[1] + 2 * (1 - t) * t * p[1] + t * t * end[1]
            poly.append((x, y))
        cur = end
        i += 1 if not nxt[2] else 2
    return poly


def glyph(font, ch, size, phase=(0.5, 0.5), ss=1):
    """(advance, rows): rows from the ascent line down, 1-bit lists; one row
    per pixel, size / upem pixels per unit, baseline at round(ascent).
    phase: where in each pixel the outline is sampled (x, y; 0.5 = centre).
    Text the game draws in its 1280 x 720 window, seen at the 1:1 art scale
    (640 x 360, nearest neighbour): half the window size, phase 0.25 or 0.75.
    ss > 1: ss x ss samples per pixel; the rows then hold the covered share
    (0 to 1) instead of 0 and 1 (smooth fonts at small sizes)."""
    if ss > 1:
        subs = [glyph(font, ch, size * ss, (phase[0], phase[1]), 1) for _ in (0,)][0]
        adv, big = subs
        h = (len(big) + ss - 1) // ss
        w = (max((len(r) for r in big), default=0) + ss - 1) // ss
        rows = [[0.0] * w for _ in range(h)]
        for y, r in enumerate(big):
            for x, v in enumerate(r):
                if v:
                    rows[y // ss][x // ss] += 1.0 / (ss * ss)
        return round(adv / ss), rows
    g = font.cmap.get(ord(ch), 0)
    sc = size / font.upem
    adv = round(font.advance(g) * sc)
    polys = [_flatten(c) for c in font.contours(g)]
    asc = round(font.ascent * sc)
    desc = round(-font.descent * sc)
    h = asc + desc
    w = max(adv, 1)
    if polys:
        w = max(w, int(max(x for p in polys for x, _ in p) * sc) + 2)
    rows = []
    for r in range(h):
        y = (asc - r - phase[1]) / sc  # the sample point, font units (y up)
        row = [0] * w
        xs = []
        for p in polys:
            for k in range(len(p)):
                (x0, y0), (x1, y1) = p[k], p[(k + 1) % len(p)]
                if (y0 <= y < y1) or (y1 <= y < y0):
                    xs.append((x0 + (y - y0) * (x1 - x0) / (y1 - y0), 1 if y1 > y0 else -1))
        xs.sort()
        wind = 0
        for k in range(len(xs) - 1):
            wind += xs[k][1]
            if wind:
                a, b = xs[k][0] * sc, xs[k + 1][0] * sc
                for c in range(w):
                    if a <= c + phase[0] < b:
                        row[c] = 1
        rows.append(row)
    return adv, rows


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    f = Font(open(argv[0], "rb").read())
    size = float(argv[1])
    out = None
    for ch in " ".join(argv[2:]):
        adv, rows = glyph(f, ch, size)
        rows = [r[:adv] + [0] * (adv - len(r[:adv])) for r in rows]
        out = rows if out is None else [a + b for a, b in zip(out, rows)]
    print("upem %d ascent %d descent %d" % (f.upem, f.ascent, f.descent))
    for r in out:
        print("".join("#" if v else "." for v in r))


if __name__ == "__main__":
    main(sys.argv[1:])
