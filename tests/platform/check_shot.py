#!/usr/bin/env python3
"""Decode the PNG files that test_platform_shot writes and compare each pixel."""
import os
import struct
import subprocess
import sys
import tempfile
import zlib


def chunks(b):
    assert b[:8] == b"\x89PNG\r\n\x1a\n"
    at = 8
    while at < len(b):
        n, kind = struct.unpack(">I4s", b[at:at + 8])
        data = b[at + 8:at + 8 + n]
        assert struct.unpack(">I", b[at + 8 + n:at + 12 + n])[0] == zlib.crc32(kind + data), kind
        yield kind, data
        at += 12 + n


def main(exe):
    with tempfile.TemporaryDirectory() as d:
        subprocess.run([exe, d], check=True)
        for k in range(4):
            c = list(chunks(open(os.path.join(d, "shot_%d.png" % k), "rb").read()))
            assert [x[0] for x in c] == [b"IHDR", b"IDAT", b"IEND"]
            assert c[0][1] == struct.pack(">IIBBBBB", 640, 480, 8, 6, 0, 0, 0)
            rows = zlib.decompress(c[1][1])  # checks the Adler sum too
            raw = struct.unpack("<%dH" % (640 * 480), open(os.path.join(d, "shot_%d.raw" % k), "rb").read())
            want = bytearray()
            for y in range(480):
                want.append(0)
                for v in raw[y * 640:y * 640 + 640]:
                    r, g, b = v >> 11, v >> 5 & 63, v & 31
                    want += bytes((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, 255))
            assert rows == bytes(want), "picture %d" % k
            print("picture %d: equal, %d bytes" % (k, len(c[1][1])))


if __name__ == "__main__":
    main(sys.argv[1])
