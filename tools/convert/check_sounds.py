#!/usr/bin/env python3
"""The sound files made two ways: by the program that runs on the device (install/in_sound.c)
and on the PC (audio.py, sound_map.py: vgmstream, oggenc). The events, their sounds and levels
and the list of the music must be the same; each effect must sound the same: its length within
2 ms and its samples against the PC's (both brought to 8000 a second; the PC's went through
OGG a second time, so they are never quite the same). About 10 seconds.

  check_sounds.py PC_PACK DEVICE_PACK      two folders with sfx.pak and music/

Needs numpy and oggdec (vorbis-tools).
"""
import concurrent.futures
import io
import os
import struct
import subprocess
import sys
import wave

import numpy as np


def load(folder):
    with open(os.path.join(folder, "sfx.pak"), "rb") as f:
        d = f.read()
    _, ns, ne, eo, lo, no, music = struct.unpack_from("<7I", d, 4)
    sounds = [d[o:o + n] for o, n in (struct.unpack_from("<II", d, 32 + 8 * i) for i in range(ns))]
    events = {}
    for i in range(ne):
        name, first, count, _ = struct.unpack_from("<IIHH", d, eo + 12 * i)
        name = d[no + name:d.index(b"\0", no + name)].decode()
        events[name] = [struct.unpack_from("<HH", d, lo + 4 * (first + k)) for k in range(count)]
    with open(os.path.join(folder, "music", "index.txt"), encoding="utf-8") as f:
        return sounds, events, music, f.read()


def samples(s):
    if s[:4] == b"GCPM":
        return struct.unpack_from("<I", s, 4)[0], np.frombuffer(s, "<i2", offset=8).astype(float)
    w = wave.open(io.BytesIO(subprocess.run(["oggdec", "-Q", "-o", "-", "-"], input=s, capture_output=True, check=True).stdout))
    a = np.frombuffer(w.readframes(1 << 30), "<i2").astype(float)
    return w.getframerate(), a.reshape(-1, w.getnchannels()).mean(1)


def low(rate, a):
    """the sound up to 4000 Hz, 8000 samples a second"""
    seconds = len(a) // rate + 1  # whole seconds: no rounding of the length, which would stretch one of the two
    a = np.concatenate([a, np.zeros(seconds * rate - len(a))])
    n = 8000 * seconds
    f = np.fft.rfft(a)
    want = n // 2 + 1
    f = f[:want] if len(f) >= want else np.concatenate([f, np.zeros(want - len(f))])
    return np.fft.irfft(f, n) * n / len(a)


def compare(p):
    (ra, a), (rb, b) = samples(p[0]), samples(p[1])
    seconds = len(a) / ra - len(b) / rb
    x, y = low(ra, a), low(rb, b)
    n = min(len(x), len(y))
    x, y = x[:n], y[:n]
    power = float(np.sqrt((x * x).sum() * (y * y).sum()))
    if power == 0:
        return abs(seconds), 1.0, 0.0, len(b)
    return abs(seconds), float((x * y).sum()) / power, 10 * np.log10((y * y).sum() / (x * x).sum()), len(b)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    pc, dev = load(sys.argv[1]), load(sys.argv[2])
    bad = 0
    for what, k in (("events, sounds, levels", 1), ("level of the music", 2), ("list of the music", 3)):
        same = pc[k] == dev[k]
        bad += not same
        print("%s: %s" % (what, "the same" if same else "DIFFERENT"))
    if len(pc[0]) != len(dev[0]):
        sys.exit("sounds: %d and %d" % (len(pc[0]), len(dev[0])))
    with concurrent.futures.ThreadPoolExecutor() as ex:
        r = list(ex.map(compare, zip(pc[0], dev[0])))
    for i, (sec, like, db, n) in enumerate(r):
        if sec > 0.002 or like < 0.9 or abs(db) > 1:
            bad += 1
            print("sound %d: %.1f ms longer or shorter, likeness %.3f, %+.2f dB, %d samples" % (i, 1000 * sec, like, db, n))
    print("%d sounds: likeness at least %.4f, level within %.2f dB" % (len(r), min(x[1] for x in r), max(abs(x[2]) for x in r)))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
