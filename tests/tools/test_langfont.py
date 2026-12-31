#!/usr/bin/env python3
"""tools/convert/langfont.py and the words of present/pr_words.c (no game data)."""
import os
import re
import struct
import sys
import tempfile
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools", "convert"))
import langfont  # noqa: E402
import tips  # noqa: E402


class LangFont(unittest.TestCase):
    def test_file(self):
        a, b = (5, 1, -2, 3, 2, b"\xf0\xf0\x0f\0"), (7, 0, 0, 0, 0, b"")
        fonts = {"text": {0x416: a, 0xE9: a, 0x20: b}, "label": {0xE9: a}}
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "x.glf")
            size = langfont.write(p, fonts)
            with open(p, "rb") as f:
                data = f.read()
        self.assertEqual(len(data), size)
        self.assertEqual(data[:8], b"GLF1" + struct.pack("<I", 2))
        places = set()
        for k, (key, glyphs) in enumerate(fonts.items()):
            name, at, n = struct.unpack_from("<8sII", data, 8 + 16 * k)
            self.assertEqual((name.rstrip(b"\0").decode(), n), (key, len(glyphs)))
            codes = []
            for i in range(n):
                code, bits, adv, x, y, w, h = struct.unpack_from("<IIbbbBB3x", data, at + 16 * i)
                codes.append(code)
                self.assertEqual((adv, x, y, w, h), glyphs[code][:5])
                self.assertEqual(data[bits:bits + (w + 1) // 2 * h], glyphs[code][5])
                if w:
                    places.add(bits)
            self.assertEqual(codes, sorted(codes))  # the program searches by halves
        self.assertEqual(len(places), 1)  # equal pictures are there once

    def test_too_large(self):
        with tempfile.TemporaryDirectory() as d, self.assertRaises(ValueError):
            langfont.write(os.path.join(d, "x.glf"), {"text": {65: (200, 0, 0, 1, 1, b"\xf0")}})

    def test_own_words(self):
        """each word of ours has 16 translations, with the same places for a name"""
        with open(os.path.join(ROOT, "present", "pr_words.c"), encoding="utf-8") as f:
            s = f.read()
        s = s[s.index("WORDS[][2]"):s.index("WORDS_ID[][2]")]
        rows = re.findall(r'\{\s*"((?:[^"\\]|\\.)*)",\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\}', s)
        self.assertGreater(len(rows), 60)
        for en, text in rows:
            t = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', text)).split("|")
            self.assertEqual(len(t), 16, en)
            for x in t:
                self.assertTrue(x.strip(), en)
                self.assertEqual(x.count("$1"), en.count("$1"), en)
        self.assertIn("Ж".lower(), langfont.own_words())

    def test_preview_languages(self):
        names = tips.language_names()  # the folders of tips/: the names that the program looks for
        self.assertEqual(len(set(names)), 16)
        self.assertNotIn("English", names)


if __name__ == "__main__":
    unittest.main()
