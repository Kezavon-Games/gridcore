#!/usr/bin/env python3
"""Unit tests for tools/convert/pngread.py with synthetic images."""

import os
import random
import struct
import sys
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "convert"))
import pngread  # noqa: E402


def chunk(ctype, body):
    return struct.pack(">I", len(body)) + ctype + body + struct.pack(">I", zlib.crc32(ctype + body))


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else (b if pb <= pc else c)


def encode(width, height, ctype, depth, rows, plte=b"", trns=b"", filters=(0,)):
    """Encode raw (packed) rows; filter type for row y is filters[y % len]."""
    channels = pngread.CHANNELS[ctype]
    bpp = max(1, channels * depth // 8)
    raw = bytearray()
    prev = bytes(len(rows[0]))
    for y, row in enumerate(rows):
        f = filters[y % len(filters)]
        out = bytearray()
        for i, v in enumerate(row):
            left = row[i - bpp] if i >= bpp else 0
            up = prev[i]
            ul = prev[i - bpp] if i >= bpp else 0
            pred = [0, left, up, (left + up) >> 1, paeth(left, up, ul)][f]
            out.append((v - pred) & 0xFF)
        raw += bytes([f]) + out
        prev = row
    data = pngread.SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, ctype, 0, 0, 0))
    if plte:
        data += chunk(b"PLTE", plte)
    if trns:
        data += chunk(b"tRNS", trns)
    data += chunk(b"IDAT", zlib.compress(bytes(raw))) + chunk(b"IEND", b"")
    return data


class PngReadTest(unittest.TestCase):
    def test_rgba_all_filters(self):
        rng = random.Random(1)
        w, h = 7, 10
        rows = [bytes(rng.randrange(256) for _ in range(w * 4)) for _ in range(h)]
        width, height, px = pngread.decode(encode(w, h, 6, 8, rows, filters=(0, 1, 2, 3, 4)))
        self.assertEqual((width, height), (w, h))
        self.assertEqual(bytes(px), b"".join(rows))

    def test_rgb_gets_opaque_alpha(self):
        rows = [bytes([10, 20, 30, 40, 50, 60])]
        _, _, px = pngread.decode(encode(2, 1, 2, 8, rows, filters=(4,)))
        self.assertEqual(bytes(px), bytes([10, 20, 30, 255, 40, 50, 60, 255]))

    def test_gray_alpha(self):
        _, _, px = pngread.decode(encode(1, 1, 4, 8, [bytes([77, 9])]))
        self.assertEqual(bytes(px), bytes([77, 77, 77, 9]))

    def test_palette_4bit_with_trns(self):
        plte = bytes([0, 0, 0, 255, 0, 0, 0, 255, 0])
        # Three pixels: indexes 1, 2, 0 packed as 4-bit values.
        rows = [bytes([0x12, 0x00])]
        _, _, px = pngread.decode(encode(3, 1, 3, 4, rows, plte=plte, trns=bytes([0])))
        self.assertEqual(bytes(px), bytes([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 0, 0]))

    def test_rejects_bad_signature_and_interlace(self):
        with self.assertRaises(pngread.PngError):
            pngread.decode(b"not a png")
        data = pngread.SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 1)) \
            + chunk(b"IDAT", zlib.compress(b"\0\0\0\0\0")) + chunk(b"IEND", b"")
        with self.assertRaises(pngread.PngError):
            pngread.decode(data)


if __name__ == "__main__":
    unittest.main()
