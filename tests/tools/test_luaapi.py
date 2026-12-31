#!/usr/bin/env python3
"""Unit tests for tools/convert/luaapi.py. Synthetic Lua only, no game data."""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "convert"))
import luaapi  # noqa: E402


def scan_source(src):
    st = luaapi.Stats()
    luaapi.analyze_file(luaapi.tokenize(src), "test.lua", st)
    return st


class TokenizerTest(unittest.TestCase):
    def test_skips_comments_and_long_strings(self):
        toks = luaapi.tokenize('--[==[ Board ]==] x = [[ Game ]] -- Pawn\ny = "Point"')
        names = [t.value for t in toks if t.kind == "name"]
        self.assertEqual(names, ["x", "y"])

    def test_keeps_identifier_strings_only(self):
        toks = luaapi.tokenize('a = "Name" b = "two words"')
        self.assertEqual([t.value for t in toks if t.kind == "string"], ["Name", ""])

    def test_line_numbers(self):
        toks = luaapi.tokenize("a\n--[[\n\n]]\nb")
        self.assertEqual([(t.value, t.line) for t in toks], [("a", 1), ("b", 5)])


class ScopeTest(unittest.TestCase):
    def test_locals_and_params_are_not_globals(self):
        st = scan_source("""
            local a = 1
            function f(p, q) return p + q + a + Engine1() end
            for i, v in ipairs(t) do print(i, v) end
        """)
        self.assertNotIn("a", st.global_reads)
        self.assertNotIn("p", st.global_reads)
        self.assertNotIn("i", st.global_reads)
        self.assertEqual(st.global_calls["Engine1"], 1)
        self.assertEqual(st.global_writes["f"], 1)

    def test_local_scope_ends(self):
        st = scan_source("do local x = 1 end y = x")
        self.assertEqual(st.global_reads["x"], 1)

    def test_table_keys_are_not_globals(self):
        st = scan_source("T = { Damage = 1, Range = Foo }")
        self.assertNotIn("Damage", st.global_reads)
        self.assertEqual(st.global_reads["Foo"], 1)

    def test_method_definitions_and_calls(self):
        st = scan_source("""
            function Skill:GetSkillEffect(p1, p2)
                local ret = SkillEffect()
                local d = SpaceDamage(p2, 1)
                d.iFire = 1
                ret:AddDamage(d)
                Board:GetPawn(p1):GetSpace()
                return ret
            end
        """)
        self.assertEqual(st.defined_methods["GetSkillEffect"], 1)
        self.assertEqual(st.method_recv["AddDamage"]["SkillEffect()"], 1)
        self.assertEqual(st.typed_fields["SpaceDamage()"]["iFire"], 1)
        self.assertEqual(st.method_recv["GetSpace"]["Board:GetPawn()"], 1)
        self.assertNotIn("self", st.global_reads)


class ClassifyTest(unittest.TestCase):
    def test_injected_global_and_entry_point(self):
        st = scan_source("""
            function SetBoard(board) Board = board end
            function Helper() return 1 end
            function Use() return Helper() + Board:GetSize() end
        """)
        d = luaapi.build(st, ["test.lua"])
        self.assertEqual([g["name"] for g in d["injected_globals"]], ["Board"])
        self.assertIn("SetBoard", d["entry_points"])
        self.assertNotIn("Helper", d["entry_points"])

    def test_status_from_wiki_only(self):
        st = scan_source("""
            function SetBoard(board) Board = board end
            function F()
                local d = SpaceDamage(Point(1, 1), 2)
                d.iDamage = 3
                return Board:GetSize(), Board:Mystery(), Board:Listed(), GetDifficulty(), TEAM_ENEMY
            end
        """)
        d = luaapi.build(st, ["test.lua"])
        wiki = {"Board": {"GetSize": "documented", "Listed": "listed"},
                "SpaceDamage": {"iDamage": "documented"}}
        rows = {(r["class"], r["name"]): (r["kind"], r["status"]) for r in luaapi.api_rows(st, d, wiki)}
        self.assertEqual(rows[("Board", "GetSize")], ("method", "known"))
        self.assertEqual(rows[("Board", "Listed")], ("method", "partly"))
        self.assertEqual(rows[("Board", "Mystery")], ("method", "unknown"))
        self.assertEqual(rows[("", "Board")], ("object", "known"))
        self.assertEqual(rows[("", "SpaceDamage")], ("constructor", "partly"))
        self.assertEqual(rows[("SpaceDamage", "iDamage")], ("field", "known"))
        self.assertEqual(rows[("", "GetDifficulty")], ("function", "unknown"))
        self.assertEqual(rows[("", "TEAM_ENEMY")], ("constant", "unknown"))

    def test_vararg_arg_is_local(self):
        st = scan_source("function f(...) return arg.n end  g = arg")
        self.assertEqual(st.global_reads["arg"], 1)  # only the read outside f


if __name__ == "__main__":
    unittest.main()
