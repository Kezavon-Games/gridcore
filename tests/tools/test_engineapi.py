#!/usr/bin/env python3
"""Tests for tools/convert/engineapi.py. Synthetic data only."""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "convert"))
import engineapi  # noqa: E402


class EngineApiTest(unittest.TestCase):
    def test_lines(self):
        data = {"engine_globals": [
            {"name": "DoThing", "calls": 3, "reads": 3},
            {"name": "TEAM_X", "calls": 0, "reads": 2},
            {"name": "VEC_A", "calls": 0, "reads": 1},
            {"name": "FLAG_ON", "calls": 0, "reads": 1},
            {"name": "GONE", "calls": 0, "reads": 1},
            {"name": "lowerObject", "calls": 0, "reads": 4},
        ]}
        consts = {"TEAM_X": 6, "VEC_A": [0, -1], "FLAG_ON": True, "GONE": "<nil>"}
        lines, counts = engineapi.api_lines(data, consts)
        self.assertEqual(lines, ["function DoThing", "boolean FLAG_ON 1", "number TEAM_X 6", "point VEC_A 0 -1"])
        self.assertEqual(counts["unknown"], 1)


if __name__ == "__main__":
    unittest.main()
