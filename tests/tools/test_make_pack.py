#!/usr/bin/env python3
"""Tests for tools/convert/make_pack.py and the squad colours. Synthetic data only."""

import os
import subprocess
import sys
import tempfile
import unittest

CONVERT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "tools", "convert"))
sys.path.insert(0, CONVERT)
import engineapi  # noqa: E402
import make_pack  # noqa: E402
import pack  # noqa: E402


def fake_game(d, leave=()):
    for n in make_pack.NEEDED:
        if n in leave:
            continue
        p = os.path.join(d, n)
        if "." in os.path.basename(n):
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "w").close()
        else:
            os.makedirs(p, exist_ok=True)


class MakePackTest(unittest.TestCase):
    def test_which_folder(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertIn("not the folder", make_pack.problem(d))
            fake_game(d, ("scripts/advanced",))
            self.assertIn("Advanced Edition", make_pack.problem(d))
            fake_game(d)
            self.assertIsNone(make_pack.problem(d))
        self.assertIn("no folder", make_pack.problem(d))

    def test_mods_stay_behind(self):
        with tempfile.TemporaryDirectory() as d:
            g, o = os.path.join(d, "g"), os.path.join(d, "o")
            fake_game(g)
            for n in ("modloader.lua", "gridcore_recorder.lua", "game.lua"):
                open(os.path.join(g, "scripts", n), "w").close()
            make_pack.copy_scripts(g, o)
            self.assertEqual(sorted(os.listdir(os.path.join(o, "scripts"))), ["advanced", "color_map.lua", "game.lua", "scripts.lua"])

    def test_nothing_is_written_over(self):
        with tempfile.TemporaryDirectory() as d:
            g, o = os.path.join(d, "g"), os.path.join(d, "o")
            fake_game(g)
            os.makedirs(o)
            keep = os.path.join(o, "mine.txt")
            open(keep, "w").close()
            for out, word in ((o, "not empty"), (os.path.join(g, "pack"), "another folder")):
                r = subprocess.run([sys.executable, os.path.join(CONVERT, "make_pack.py"), g, out], capture_output=True, text=True)
                self.assertNotEqual(r.returncode, 0)
                self.assertIn(word, r.stderr)
            self.assertEqual(os.listdir(o), ["mine.txt"])
            self.assertFalse(os.path.exists(os.path.join(g, "pack")))

    def test_squad_colors(self):
        row = "{" + ",".join("GL_Color(%d, 2, 3)" % i for i in range(8)) + ", }"
        text = "local t = {\n--#0\n" + row + ",\n--[[\n" + row.replace("2, 3", "9, 9") + ",]]\n" + row.replace("2, 3", "4, 5") + ",\n-- " + row + "\n}"
        got = pack.squad_colors(text)
        self.assertEqual(len(got), 2)
        self.assertEqual(got[1][7], bytes((7, 4, 5)))

    def test_constants_file(self):
        c = engineapi.constants_from_log(os.path.join(CONVERT, "engine_constants.txt"))
        self.assertGreater(len(c), 100)
        self.assertTrue(any(isinstance(v, list) for v in c.values()))


if __name__ == "__main__":
    unittest.main()
