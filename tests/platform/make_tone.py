#!/usr/bin/env python3
"""make_tone.py OUT [SECONDS]: write a 0.5 s 440 Hz stereo 48 kHz 16-bit WAV (test data for gp_music; made at test time)."""
import math
import struct
import sys
import wave

with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(48000)
    frames = bytearray()
    for i in range(int(48000 * float(sys.argv[2])) if len(sys.argv) > 2 else 24000):
        v = int(12000 * math.sin(2 * math.pi * 440 * i / 48000))
        frames += struct.pack("<hh", v, v)
    w.writeframes(bytes(frames))
