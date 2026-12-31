#!/usr/bin/env python3
"""Minimal PNG decoder (standard library only) for the converter.

Supports what the game's art uses (checked on the tester's files):
non-interlaced, bit depth 8 for color types 0, 2, 4, 6, and bit depth
1, 2, 4 or 8 for palette images (type 3, with optional tRNS).

decode(data) returns (width, height, pixels), where pixels is a bytearray
of RGBA, 4 bytes per pixel, rows top to bottom.
"""

import struct
import zlib

SIGNATURE = b"\x89PNG\r\n\x1a\n"
CHANNELS = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}


class PngError(ValueError):
    pass


def _chunks(data):
    if data[:8] != SIGNATURE:
        raise PngError("not a PNG file")
    pos = 8
    while pos + 8 <= len(data):
        length, ctype = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if len(body) != length:
            raise PngError("truncated chunk")
        yield ctype, body
        if ctype == b"IEND":
            return
        pos += 12 + length
    raise PngError("no IEND chunk")


def _paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def _unfilter(raw, height, stride, bpp):
    out = bytearray(height * stride)
    prev = bytearray(stride)
    pos = 0
    for y in range(height):
        ftype = raw[pos]
        line = bytearray(raw[pos + 1:pos + 1 + stride])
        pos += 1 + stride
        if ftype == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 0xFF
        elif ftype == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif ftype == 3:
            for i in range(stride):
                left = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(stride):
                left = line[i - bpp] if i >= bpp else 0
                upleft = prev[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + _paeth(left, prev[i], upleft)) & 0xFF
        elif ftype != 0:
            raise PngError(f"bad filter type {ftype}")
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return out


def decode(data):
    ihdr = None
    palette = b""
    trns = b""
    idat = []
    for ctype, body in _chunks(data):
        if ctype == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif ctype == b"PLTE":
            palette = body
        elif ctype == b"tRNS":
            trns = body
        elif ctype == b"IDAT":
            idat.append(body)
    if ihdr is None:
        raise PngError("no IHDR chunk")
    width, height, depth, ctype, _, _, interlace = ihdr
    if interlace:
        raise PngError("interlaced PNG is not supported")
    if ctype not in CHANNELS or (ctype != 3 and depth != 8) or depth not in (1, 2, 4, 8):
        raise PngError(f"unsupported PNG: color type {ctype}, depth {depth}")
    channels = CHANNELS[ctype]
    stride = (width * channels * depth + 7) // 8
    bpp = max(1, channels * depth // 8)
    try:
        raw = zlib.decompress(b"".join(idat))
    except zlib.error as e:
        raise PngError(f"bad image data: {e}") from None
    if len(raw) < height * (stride + 1):
        raise PngError("image data too short")
    px = _unfilter(raw, height, stride, bpp)

    out = bytearray(width * height * 4)
    o = 0
    for y in range(height):
        row = px[y * stride:(y + 1) * stride]
        if ctype == 6:
            out[o:o + width * 4] = row
            o += width * 4
            continue
        for x in range(width):
            if ctype == 2:
                r, g, b = row[x * 3:x * 3 + 3]
                a = 255
            elif ctype == 0:
                r = g = b = row[x]
                a = 255
            elif ctype == 4:
                r = g = b = row[x * 2]
                a = row[x * 2 + 1]
            else:
                per_byte = 8 // depth
                byte = row[x // per_byte]
                shift = 8 - depth * (x % per_byte + 1)
                idx = (byte >> shift) & ((1 << depth) - 1)
                if idx * 3 + 3 > len(palette):
                    raise PngError("palette index out of range")
                r, g, b = palette[idx * 3:idx * 3 + 3]
                a = trns[idx] if idx < len(trns) else 255
            out[o:o + 4] = bytes((r, g, b, a))
            o += 4
    return width, height, out


def read(path):
    with open(path, "rb") as f:
        return decode(f.read())
