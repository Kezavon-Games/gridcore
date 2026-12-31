#!/usr/bin/env python3
"""G7 step 2: measure where the game draws an image, from a game picture.

The bot VM shows 16-bit colour, so a picture's pixels are RGB565 values, the
same as the pack. The game draws at an integer zoom (2x in a 1280 x 720
client). The tool shrinks the picture by the zoom (one pixel per block, for
each block phase) and finds the places where an extracted image matches:
the share of its opaque pixels that are equal in RGB565.

Pictures and art stay outside the repository; the tool prints numbers only.

Usage:
    art_measure.py PICTURE IMAGE.png [IMAGE.png ...] [--zoom 2] [--min 0.85]
Prints: image, phase, x, y (top-left corner at 1x in the shrunk picture), share.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pngread  # noqa: E402


def rgb565(rgba, i):
    return ((rgba[i] >> 3) << 11) | ((rgba[i + 1] >> 2) << 5) | (rgba[i + 2] >> 3)


def shrink(w, h, rgba, zoom, px, py):
    """1x picture: one pixel per zoom block, starting at (px, py)."""
    W, H = (w - px) // zoom, (h - py) // zoom
    out = [0] * (W * H)
    for y in range(H):
        row = (py + y * zoom) * w
        for x in range(W):
            out[y * W + x] = rgb565(rgba, (row + px + x * zoom) * 4)
    return W, H, out


def template(path):
    """(w, h, [(dx, dy, rgb565)] of the opaque pixels)."""
    w, h, rgba = pngread.read(path)
    pts = []
    for y in range(h):
        for x in range(w):
            i = (y * w + x) * 4
            if rgba[i + 3] >= 128:
                pts.append((x, y, rgb565(rgba, i)))
    return w, h, pts


def matches(pic, tpl, min_share):
    """Yield (x, y, share) where at least min_share of the opaque pixels are equal."""
    W, H, px = pic
    w, h, pts = tpl
    if not pts:
        return
    step = max(1, len(pts) // 48)
    probe = pts[::step]
    need_probe = int(len(probe) * min_share)
    need = len(pts) * min_share
    for y in range(-h + 1, H):
        for x in range(-w + 1, W):
            ok = 0
            for dx, dy, v in probe:
                X, Y = x + dx, y + dy
                if 0 <= X < W and 0 <= Y < H and px[Y * W + X] == v:
                    ok += 1
            if ok < need_probe:
                continue
            ok = 0
            for dx, dy, v in pts:
                X, Y = x + dx, y + dy
                if 0 <= X < W and 0 <= Y < H and px[Y * W + X] == v:
                    ok += 1
            if ok >= need:
                yield x, y, ok / len(pts)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("picture")
    ap.add_argument("images", nargs="+")
    ap.add_argument("--zoom", type=int, default=2)
    ap.add_argument("--min", type=float, default=0.85)
    a = ap.parse_args(argv)
    w, h, rgba = pngread.read(a.picture)
    tpls = [(p, template(p)) for p in a.images]
    for py in range(a.zoom):
        for px in range(a.zoom):
            pic = shrink(w, h, rgba, a.zoom, px, py)
            for path, tpl in tpls:
                for x, y, s in matches(pic, tpl, a.min):
                    print("%s phase %d,%d at %d %d share %.3f" % (os.path.basename(path), px, py, x, y, s))


if __name__ == "__main__":
    main(sys.argv[1:])
