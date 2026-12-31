#!/usr/bin/env python3
"""tools/convert/sound_map.py on made-up banks (no game data)."""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "convert"))
import sound_map as sm  # noqa: E402


def chunk(cid, body):
    return cid + struct.pack("<I", len(body)) + body + (b"\0" if len(body) & 1 else b"")


def lst(kind, *parts):
    return chunk(b"LIST", kind + b"".join(parts))


def riff(*parts):
    return chunk(b"RIFF", b"FEV " + b"".join(parts))


def x16(n):
    assert n < 0x8000
    return struct.pack("<H", n)


def u24(v):
    return bytes((v & 255, v >> 8 & 255, v >> 16 & 255))


def guid(k):
    return bytes([k]) * 16


def strings_bank(paths):
    """a 24-bit radix tree: a root (no string) and one leaf a path (its whole
    text in one segment)"""
    blob = b""
    keys = [0xFFFFFF]
    for p in paths:
        keys.append(len(blob))
        blob += p.encode() + b"\0"
    nodes = b"".join(struct.pack("<II", k, 0) for k in keys)
    body = struct.pack("<I", 1)
    body += x16(len(keys) << 1) + struct.pack("<H", 8) + nodes
    body += x16(len(paths) << 1) + struct.pack("<H", 16) + b"".join(guid(10 + i) for i in range(len(paths)))
    body += x16(len(blob)) + blob
    body += x16(len(paths)) + b"".join(u24(1 + i) for i in range(len(paths)))
    body += x16(len(keys)) + u24(0xFFFFFF) + b"".join(u24(0) for _ in paths)
    return riff(chunk(b"STDT", body))


def wav(g, sub):
    return chunk(b"WAV ", g + struct.pack("<H", 12) + struct.pack("<ii", 0, sub) + b"\0" * 4)


class SoundMapTest(unittest.TestCase):
    def test_string_table(self):
        names = sm.string_table(strings_bank(["event:/a/b", "bus:/c"]))
        self.assertEqual(names[guid(10)], "event:/a/b")
        self.assertEqual(names[guid(11)], "bus:/c")

    def test_event_to_its_waveforms(self):
        # event 10 -> timeline 20 -> a waveform instrument 30 (WAIB + INST
        # siblings) -> waveform 40 (subsound 4); event 11 -> an event
        # instrument 31 -> event 10's sounds; a bus 50 that both events name
        # is not a way to the waveforms (its link to waveform 41 is ignored)
        b = riff(lst(b"PROJ",
                     lst(b"EVTS",
                         lst(b"EVNT", chunk(b"EVTB", guid(10) + guid(20) + guid(50))),
                         lst(b"EVNT", chunk(b"EVTB", guid(11) + guid(21) + guid(50)))),
                     lst(b"TLNS",
                         lst(b"TMLN", chunk(b"TLNB", guid(20) + guid(30))),
                         lst(b"TMLN", chunk(b"TLNB", guid(21) + guid(31)))),
                     lst(b"WAIS", lst(b"WAIT", chunk(b"WAIB", b"\1" * 16 + guid(40)), chunk(b"INST", guid(30)))),
                     lst(b"EVIS", lst(b"EVIT", chunk(b"EVIB", guid(31) + guid(10)))),
                     lst(b"IBSS", lst(b"IBUS", chunk(b"IBSB", guid(50) + guid(41)))),
                     lst(b"WAVS", wav(guid(40), 4), wav(guid(41), 7))))
        ev = sm.bank_events(b)
        self.assertEqual(ev[guid(10)], [4])
        self.assertEqual(ev[guid(11)], [4])

    def test_levels(self):
        # event 10: timeline 20 -> a waveform instrument 30 (-2 dB) on track 60
        # (-6 dB) of the master track 61 (-1 dB); a playlist 32 (0 dB) on track
        # 60 with instrument 33 (-3 dB); its input bus 62 -> mixer bus 63
        # (-0.5 dB). Event 11 plays event 10 by an event instrument (-4 dB) on
        # its own master track 64.
        def bus(kind, head, g, out, db, fx=b""):
            lists = (struct.pack("<HH", 3, 16) + fx if fx else x16(1)) + x16(1)
            return lst(kind, chunk(head, g + struct.pack("<H", 24) + out + b"\0" * 8),
                       chunk(b"BUS ", b"\1" + struct.pack("<I", 2) + lists + struct.pack("<Hff", 8, db, 0) + b"\0" * 12))

        def inst(db, out):
            return chunk(b"INST", b"\0" * 16 + struct.pack("<ff", db, 5.0) + b"\0" * 57 + struct.pack("<H", 24) + out + b"\0" * 24)

        zero = bytes(16)
        b = riff(lst(b"PROJ",
                     lst(b"EVTS",
                         lst(b"EVNT", chunk(b"EVTB", guid(10) + zero + guid(20) + guid(62) + guid(61))),
                         lst(b"EVNT", chunk(b"EVTB", guid(11) + zero + guid(21) + guid(62) + guid(64)))),
                     lst(b"TLNS",
                         lst(b"TMLN", chunk(b"TLNB", guid(20) + b"\5" + guid(30) + guid(32))),
                         lst(b"TMLN", chunk(b"TLNB", guid(21) + guid(31)))),
                     lst(b"WAIS",
                         lst(b"WAIT", chunk(b"WAIB", guid(30) + guid(40)), inst(-2.0, guid(60))),
                         lst(b"WAIT", chunk(b"WAIB", guid(33) + guid(41)), inst(-3.0, zero))),
                     lst(b"MUIS", lst(b"MUIT", chunk(b"MUIB", guid(32)), chunk(b"PLST", b"\2" * 4 + guid(33)),
                                      inst(0.0, guid(60)))),
                     lst(b"EVIS", lst(b"EVIT", chunk(b"EVIB", guid(31) + guid(10)), inst(-4.0, guid(64)))),
                     lst(b"IBSS", bus(b"IBUS", b"IBSB", guid(62), guid(63), 0.0)),
                     lst(b"GBSS", bus(b"GBUS", b"GBSB", guid(60), guid(61), -6.0, guid(70)),
                         bus(b"GBUS", b"GBSB", guid(63), zero, -0.5)),
                     lst(b"MBSS", bus(b"MBUS", b"MBSB", guid(61), zero, -1.0),
                         bus(b"MBUS", b"MBSB", guid(64), zero, 0.0)),
                     lst(b"WAVS", wav(guid(40), 4), wav(guid(41), 7))))
        lv = sm.bank_levels([riff(), b])
        self.assertEqual(lv[guid(10)], {(1, 4): -9.5, (1, 7): -10.5})
        self.assertEqual(lv[guid(11)], {(1, 4): -13.5, (1, 7): -14.5})
        self.assertEqual(sm.level(0.0), 4096)
        self.assertEqual(sm.level(-6.0206), 2048)

    def test_music_tracks(self):
        # event 10: an intro (0 to 1 s, sound 4), then two layers at 1 s, 10 s
        # long: sound 7 on bus 60 (0 dB at parameter 0, -42 at 1), sound 8 on
        # bus 61 (the other way); a loop from the marker at 1 s to 9 s.
        # Event 11: sound 7 after 1.2 s, no loop
        def boxes(*b):
            return x16(len(b) << 1 | 1) + (struct.pack("<H", 24) if b else b"") + b"".join(
                g + struct.pack("<II", int(s * 48000), int(n * 48000)) for g, s, n in b)

        def inst(out, count):
            return chunk(b"INST", b"\0" * 16 + struct.pack("<ffi", 0.0, 0.0, count) + b"\0" * 53 + struct.pack("<H", 24) + out + b"\0" * 24)

        def curve(g, *pts):
            return chunk(b"CURV", g + bytes(16) + struct.pack("<HH", len(pts) << 1 | 1, 16) +
                         b"".join(struct.pack("<ffff", x, y, 0, 0) for x, y in pts))

        zero = bytes(16)
        mark = x16(3) + struct.pack("<H", 22) + guid(70) + struct.pack("<I", 48000) + x16(0)
        b = riff(lst(b"PROJ",
                     lst(b"EVTS",
                         lst(b"EVNT", chunk(b"EVTB", guid(10) + zero + guid(20) + zero + zero)),
                         lst(b"EVNT", chunk(b"EVTB", guid(11) + zero + guid(21) + zero + zero))),
                     lst(b"TLNS",
                         lst(b"TMLN", chunk(b"TLNB", guid(20) + zero + boxes((guid(31), 1, 10), (guid(32), 1, 10)) +
                                            boxes((guid(30), 0, 1)) + x16(1) + mark),
                             lst(b"TRNS", lst(b"TRAN", chunk(b"TRNB", guid(70) * 2 + struct.pack("<II", 432000, 432000))))),
                         lst(b"TMLN", chunk(b"TLNB", guid(21) + zero + boxes() + boxes((guid(33), 1.2, 10)) + x16(1) + x16(1)))),
                     lst(b"WAIS",
                         lst(b"WAIT", chunk(b"WAIB", guid(30) + guid(40)), inst(zero, 0)),
                         lst(b"WAIT", chunk(b"WAIB", guid(31) + guid(41)), inst(guid(60), 0)),
                         lst(b"WAIT", chunk(b"WAIB", guid(32) + guid(42)), inst(guid(61), 0)),
                         lst(b"WAIT", chunk(b"WAIB", guid(33) + guid(41)), inst(zero, 0))),
                     lst(b"CTRS", chunk(b"CTRL", guid(80) + guid(60) + guid(90) + struct.pack("<i", 0)),
                         chunk(b"CTRL", guid(81) + guid(61) + guid(91) + struct.pack("<i", 0))),
                     lst(b"CRVS", curve(guid(90), (0.0, 0.0), (1.0, -42.0)), curve(guid(91), (0.0, -42.0), (1.0, 0.0))),
                     lst(b"WAVS", wav(guid(40), 4), wav(guid(41), 7), wav(guid(42), 8))))
        t = sm.music_tracks(b)
        self.assertEqual(t[guid(10)], {"sub": 7, "intro": 4, "delay": 0.0, "loop": 8.0, "once": False})
        self.assertEqual(sm.music_tracks(b, 1.0)[guid(10)]["sub"], 8)
        self.assertEqual(t[guid(11)], {"sub": 7, "intro": None, "delay": 1.2, "loop": None, "once": True})

    def test_measured_levels(self):
        import tempfile
        with tempfile.NamedTemporaryFile("w", suffix=".txt") as f:
            f.write("# a note\n/ui/a/b 3.3\n/ui/c -1.5 # why\n\nbad line here x\n")
            f.flush()
            self.assertEqual(sm.measured(f.name), {"/ui/a/b": 3.3, "/ui/c": -1.5})
        self.assertEqual(sm.measured("/no/such/file"), {})


if __name__ == "__main__":
    unittest.main()
