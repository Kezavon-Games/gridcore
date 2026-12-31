#!/usr/bin/env python3
"""Spike 0.2: list the engine API that the game's Lua scripts use.

Reads every .lua file under <game_path>/scripts (localization excluded) and
finds names that the scripts use but never define. Those come from the engine
(or from the Lua standard library). Prints names and counts only, never script
text.

Method:
    A Lua 5.1 tokenizer plus a light scope tracker (locals, parameters, loop
    variables). A name that is not a local is a global. A global that a script
    assigns or defines with "function Name" is script-defined. Every other
    global is engine-provided or standard library.
    Method calls "x:Name(" whose name no script defines are engine methods.
    Fields read or written on values that come from engine constructors
    (for example "local d = SpaceDamage(...)" then "d.iDamage = 1") are
    engine fields.
    Methods that the scripts define but never call are probably callbacks
    that the engine calls.

Known limits: no full parser. Types of values are tracked only for locals
assigned directly from an engine constructor or global. Dynamic access
(_G[name], string keys) is counted but not resolved.

Commands:
    report            print the report as Markdown to stdout.
    json FILE         write the full data (names, counts, files) as JSON.

Usage:
    python3 tools/convert/luaapi.py report > <work_path>/lua-api-raw.md
"""

import argparse
import collections
import json
import os
import re
import sys

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CONFIG_PATH = os.environ.get("GRIDCORE_CONFIG") or os.path.join(REPO_ROOT, "config", "local.toml")  # another one: make_pack.py
SCRIPTS_RELPATH = "scripts"
EXCLUDE_DIRS = {"localization"}

KEYWORDS = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
    "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true",
    "until", "while",
}
# Lua 5.1 base library and standard library tables.
LUA_STDLIB = {
    "assert", "collectgarbage", "dofile", "error", "getfenv", "getmetatable",
    "ipairs", "load", "loadfile", "loadstring", "next", "pairs", "pcall",
    "print", "rawequal", "rawget", "rawset", "select", "setfenv",
    "setmetatable", "tonumber", "tostring", "type", "unpack", "xpcall",
    "module", "require", "_G", "_VERSION", "coroutine", "debug", "io", "math",
    "os", "package", "string", "table", "gcinfo", "newproxy",
}
# Methods of Lua strings and io file handles (called with ":").
LUA_METHODS = {
    "byte", "find", "format", "gmatch", "gsub", "len", "lower", "match", "rep",
    "reverse", "sub", "upper", "close", "flush", "lines", "read", "seek",
    "setvbuf", "write",
}


def read_config_value(key):
    if not os.path.isfile(CONFIG_PATH):
        return None
    # Minimal parse so the tool also runs on Python < 3.11 (no tomllib).
    with open(CONFIG_PATH, encoding="utf-8") as f:
        for line in f:
            m = re.match(r'\s*' + key + r'\s*=\s*"(.*)"\s*$', line)
            if m:
                return m.group(1) or None
    return None


# ---------------------------------------------------------------- tokenizer

TOKEN_RE = re.compile(r"""
    (?P<ws>\s+)
  | (?P<lcomment>--\[(?P<lceq>=*)\[)
  | (?P<comment>--[^\n]*)
  | (?P<lstring>\[(?P<lseq>=*)\[)
  | (?P<name>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<number>0[xX][0-9a-fA-F]+|(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)
  | (?P<string>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')
  | (?P<op>\.\.\.|\.\.|==|~=|<=|>=|[-+*/%^\#<>=(){}\[\];:,.])
""", re.VERBOSE | re.DOTALL)


class Token:
    __slots__ = ("kind", "value", "line")

    def __init__(self, kind, value, line):
        self.kind, self.value, self.line = kind, value, line


def tokenize(src):
    """Return a list of tokens (kind: name, keyword, number, string, op)."""
    tokens, pos, line, n = [], 0, 1, len(src)
    while pos < n:
        m = TOKEN_RE.match(src, pos)
        if not m:
            raise SyntaxError(f"line {line}: cannot tokenize {src[pos:pos + 10]!r}")
        kind = m.lastgroup
        text = m.group(0)
        if kind in ("lcomment", "lstring"):
            eq = m.group("lceq" if kind == "lcomment" else "lseq")
            close = "]" + eq + "]"
            end = src.find(close, m.end())
            if end < 0:
                raise SyntaxError(f"line {line}: unclosed long bracket")
            text = src[pos:end + len(close)]
            if kind == "lstring":
                tokens.append(Token("string", "", line))
            pos = end + len(close)
        else:
            if kind == "name":
                tokens.append(Token("keyword" if text in KEYWORDS else "name", text, line))
            elif kind in ("number", "op"):
                tokens.append(Token(kind, text, line))
            elif kind == "string":
                # Keep the contents only for short identifier-like strings
                # (used to spot _G["Name"]); drop everything else.
                inner = text[1:-1]
                tokens.append(Token("string", inner if re.fullmatch(r"[A-Za-z_]\w*", inner) else "", line))
            pos = m.end()
        line += text.count("\n")
    return tokens


# ---------------------------------------------------------------- analysis

class Stats:
    def __init__(self):
        self.global_reads = collections.Counter()      # name -> count
        self.global_calls = collections.Counter()      # name(...) -> count
        self.global_writes = collections.Counter()
        self.global_files = collections.defaultdict(set)
        self.field_defs = collections.Counter()        # "Global.field" written
        self.global_fields = collections.Counter()     # "Global.field" read (engine globals only, filtered later)
        self.method_calls = collections.Counter()      # method name -> count
        self.method_recv = collections.defaultdict(collections.Counter)
        self.method_files = collections.defaultdict(set)
        self.defined_methods = collections.Counter()   # method/field names that hold script functions
        self.typed_fields = collections.defaultdict(collections.Counter)   # type -> field -> count
        self.typed_methods = collections.defaultdict(collections.Counter)  # type -> method -> count
        self.global_func_defs = collections.Counter()  # "function Name(" at any depth
        self.injected = collections.Counter()          # "Global = param" inside a function
        self.other_writes = collections.Counter()      # every other global write
        self.dynamic_global = 0
        self.dynamic_global_names = collections.Counter()
        self.parse_errors = []


OPENERS = {"function", "do", "then", "repeat"}


def analyze_file(tokens, rel, st):
    scopes = [set()]        # stack of local-name sets
    types = [{}]            # parallel stack: local name -> type label
    blocks = []             # parallel to scopes[1:]: block kind
    brackets = []           # stack of "(", "{", "["
    pending_do = 0          # "for"/"while" waiting for their "do"

    def is_local(name):
        return any(name in s for s in scopes)

    def type_of(name):
        for t in reversed(types):
            if name in t:
                return t[name]
        return None

    def declare(name, typ=None):
        scopes[-1].add(name)
        types[-1][name] = typ

    def push(kind):
        scopes.append(set())
        types.append({})
        blocks.append(kind)

    def pop():
        if blocks:
            scopes.pop()
            types.pop()
            blocks.pop()

    def peek(i):
        return tokens[i] if i < len(tokens) else Token("eof", "", 0)

    def read_params(i):
        # i points at "(" after "function [name]"; declare params, return index after ")".
        i += 1
        while i < len(tokens) and tokens[i].value != ")":
            if tokens[i].kind == "name":
                declare(tokens[i].value)
            elif tokens[i].value == "...":
                # Lua 5.1 (LUA_COMPAT_VARARG): a vararg function has a local "arg" table.
                declare("arg")
            i += 1
        return i + 1

    def ctor_type(i):
        """Type label for the expression starting at i, if it is Global(...) or Global."""
        t = peek(i)
        if t.kind == "name" and not is_local(t.value):
            nxt = peek(i + 1).value
            if nxt in ("(", "{", "\""):
                return t.value + "()"
            if nxt == ":" and peek(i + 2).kind == "name":
                return f"{t.value}:{peek(i + 2).value}()"
            if nxt not in (".", "["):
                return t.value
        return None

    def chained_label(close):
        """For "X:M(...)" ending at the ")" index close, return "X:M()" if X is not a local."""
        depth, j = 0, close
        while j >= 0:
            if tokens[j].value == ")":
                depth += 1
            elif tokens[j].value == "(":
                depth -= 1
                if depth == 0:
                    break
            j -= 1
        if j >= 3 and tokens[j - 1].kind == "name" and tokens[j - 2].value == ":" \
                and tokens[j - 3].kind == "name":
            recv = tokens[j - 3].value
            if is_local(recv):
                recv = type_of(recv) or None
            if recv and (j < 4 or tokens[j - 4].value not in (".", ":")):
                return f"{recv}:{tokens[j - 1].value}()"
        return None

    i = 0
    while i < len(tokens):
        t = tokens[i]
        v = t.value
        prev = tokens[i - 1] if i else Token("bof", "", 0)

        if t.kind == "op":
            if v in "({[":
                brackets.append(v)
            elif v in ")}]":
                if brackets:
                    brackets.pop()
            i += 1
            continue

        if t.kind == "keyword":
            if v == "function":
                # function Name / function a.b.c / function a:b / anonymous
                j = i + 1
                if peek(j).kind == "name":
                    head = peek(j).value
                    path = [head]
                    j += 1
                    is_method = False
                    while peek(j).value in (".", ":") and peek(j + 1).kind == "name":
                        is_method = is_method or peek(j).value == ":"
                        path.append(peek(j + 1).value)
                        j += 2
                    if len(path) == 1:
                        if not is_local(head):
                            st.global_writes[head] += 1
                            st.global_func_defs[head] += 1
                            st.other_writes[head] += 1
                            st.global_files[head].add(rel)
                    else:
                        if not is_local(head):
                            st.global_reads[head] += 1
                            st.global_files[head].add(rel)
                            st.field_defs[f"{head}.{path[1]}"] += 1
                        st.defined_methods[path[-1]] += 1
                    push("function")
                    if is_method:
                        declare("self")
                    i = read_params(j)
                    continue
                # Anonymous function: was it assigned to a field or key?
                if prev.value == "=" and i >= 2 and tokens[i - 2].kind == "name":
                    st.defined_methods[tokens[i - 2].value] += 1
                push("function")
                i = read_params(i + 1)
                continue
            if v == "local":
                if peek(i + 1).value == "function":
                    declare(peek(i + 2).value)
                    push("function")
                    i = read_params(i + 3)
                    continue
                j = i + 1
                names = []
                while peek(j).kind == "name":
                    names.append(peek(j).value)
                    j += 1
                    if peek(j).value == ",":
                        j += 1
                    else:
                        break
                typ = ctor_type(j + 1) if peek(j).value == "=" and len(names) == 1 else None
                # Declare after the expression starts: "local x = x" reads the outer x.
                # Good enough to declare now except for that pattern.
                if typ is None and peek(j).value == "=" and peek(j + 1).value in names:
                    pass
                for nm in names:
                    declare(nm, typ)
                i = j
                continue
            if v in ("for", "while"):
                push(v)
                pending_do += 1
                if v == "for":
                    j = i + 1
                    while peek(j).kind == "name" or peek(j).value == ",":
                        if peek(j).kind == "name":
                            declare(peek(j).value)
                        j += 1
                    i = j
                    continue
                i += 1
                continue
            if v == "do":
                if pending_do:
                    pending_do -= 1
                else:
                    push("do")
                i += 1
                continue
            if v == "if":
                push("if")
            elif v in ("elseif", "else"):
                scopes[-1].clear()
                types[-1].clear()
            elif v == "repeat":
                push("repeat")
            elif v in ("end", "until"):
                pop()
            i += 1
            continue

        if t.kind != "name":
            i += 1
            continue

        nxt = peek(i + 1)
        # Field or method names after "." or ":"
        if prev.value in (".", ":"):
            base = tokens[i - 2] if i >= 2 else None
            if prev.value == ":":
                st.method_calls[v] += 1
                st.method_files[v].add(rel)
                if base is not None and base.kind == "name":
                    bt = type_of(base.value) if is_local(base.value) else base.value
                    label = bt if bt else ("self" if base.value == "self" else "local")
                    st.method_recv[v][label] += 1
                    if bt:
                        st.typed_methods[bt][v] += 1
                elif base is not None and base.value == ")":
                    label = chained_label(i - 2) or "expr"
                    st.method_recv[v][label] += 1
                    if label != "expr":
                        st.typed_methods[label][v] += 1
                else:
                    st.method_recv[v]["expr"] += 1
            elif base is not None and base.kind == "name" and (i < 3 or tokens[i - 3].value not in (".", ":")):
                if is_local(base.value):
                    bt = type_of(base.value)
                    if bt:
                        st.typed_fields[bt][v] += 1
                else:
                    if nxt.value == "=" :
                        st.field_defs[f"{base.value}.{v}"] += 1
                    else:
                        st.global_fields[f"{base.value}.{v}"] += 1
            i += 1
            continue
        # Table constructor key: { name = ... }
        if brackets and brackets[-1] == "{" and nxt.value == "=" and prev.value in ("{", ",", ";"):
            i += 1
            continue
        if is_local(v):
            # x = Ctor(...) re-types a local
            if nxt.value == "=" and prev.value not in (".", ":"):
                typ = ctor_type(i + 2)
                for s, ty in zip(reversed(scopes), reversed(types)):
                    if v in s:
                        ty[v] = typ
                        break
            i += 1
            continue
        # Global name.
        st.global_files[v].add(rel)
        stmt_start = prev.kind in ("bof", "keyword") and prev.value not in ("return", "and", "or", "not", "in") \
            or prev.value in (")", "]", "}", ";") or prev.kind in ("name", "number", "string")
        if nxt.value == "=" and not brackets:
            st.global_writes[v] += 1
            rhs, after = peek(i + 2), peek(i + 3)
            in_func = "function" in blocks
            if in_func and rhs.kind == "name" and is_local(rhs.value) and after.value not in (".", ":", "[", "("):
                st.injected[v] += 1
            else:
                st.other_writes[v] += 1
        elif nxt.value == "," and stmt_start and not brackets:
            # a, b = ... at statement level: find the "=" before a call/newline-ish break
            j = i + 1
            while peek(j).value == "," and peek(j + 1).kind == "name":
                j += 2
            if peek(j).value == "=":
                st.global_writes[v] += 1
                st.other_writes[v] += 1
            else:
                st.global_reads[v] += 1
        else:
            st.global_reads[v] += 1
            if nxt.value in ("(", "{") or nxt.kind == "string":
                st.global_calls[v] += 1
            if v == "_G" and nxt.value == "[":
                st.dynamic_global += 1
                if peek(i + 2).kind == "string" and peek(i + 2).value:
                    st.dynamic_global_names[peek(i + 2).value] += 1
        i += 1


def scan(scripts_dir):
    st = Stats()
    files = []
    for root, dirs, names in os.walk(scripts_dir):
        dirs[:] = sorted(d for d in dirs if d not in EXCLUDE_DIRS)
        for nm in sorted(names):
            if nm.endswith(".lua"):
                files.append(os.path.join(root, nm))
    for path in files:
        rel = os.path.relpath(path, scripts_dir).replace(os.sep, "/")
        with open(path, encoding="utf-8", errors="replace") as f:
            src = f.read()
        if src.startswith("﻿"):
            src = src[1:]
        try:
            analyze_file(tokenize(src), rel, st)
        except SyntaxError as e:
            st.parse_errors.append(f"{rel}: {e}")
    return st, [os.path.relpath(p, scripts_dir).replace(os.sep, "/") for p in files]


def classify(st):
    """Split globals and methods into script-defined and engine-provided."""
    # A global that scripts only write as "G = param" inside a setter function
    # is an engine object handed in at run time (example: SetBoard(board)).
    injected = sorted(n for n in st.injected if st.injected[n] and st.global_reads[n])
    defined = set(st.other_writes) - set(n for n in injected if st.other_writes[n] == 0)
    used = set(st.global_reads) | set(st.global_calls)
    engine = sorted(n for n in used - defined if n not in LUA_STDLIB)
    stdlib = sorted(n for n in used if n in LUA_STDLIB)
    engine_methods = sorted(m for m in st.method_calls
                            if m not in st.defined_methods and m not in LUA_METHODS)
    callbacks = sorted(m for m in st.defined_methods if m not in st.method_calls)
    # Engine-global fields read: Global.field where Global is engine-provided.
    eng = set(engine)
    engine_fields = collections.Counter({k: c for k, c in st.global_fields.items()
                                         if k.split(".")[0] in eng})
    entry_points = sorted(n for n in st.global_func_defs
                          if st.global_reads[n] == 0 and st.global_calls[n] == 0)
    return engine, stdlib, engine_methods, callbacks, engine_fields, injected, entry_points


def build(st, files):
    engine, stdlib, engine_methods, callbacks, engine_fields, injected, entry_points = classify(st)
    eng = set(engine) | set(injected)
    # Method names that scripts also define, but that are called on engine objects.
    shared = collections.Counter()
    for m, recv in st.method_recv.items():
        if m in st.defined_methods and m not in LUA_METHODS:
            n = sum(c for r, c in recv.items() if r.split("(")[0].split(":")[0] in eng)
            if n:
                shared[m] = n
    data = {
        "files": len(files),
        "parse_errors": st.parse_errors,
        "engine_globals": [{"name": n, "reads": st.global_reads[n], "calls": st.global_calls[n],
                            "files": len(st.global_files[n])} for n in engine],
        "stdlib": [{"name": n, "uses": st.global_reads[n]} for n in stdlib],
        "engine_global_fields": [{"name": k, "uses": c} for k, c in engine_fields.most_common()],
        "engine_methods": [{"name": m, "calls": st.method_calls[m], "files": len(st.method_files[m]),
                            "receivers": dict(st.method_recv[m].most_common(6))} for m in engine_methods],
        "typed_fields": {t: dict(c.most_common()) for t, c in st.typed_fields.items()
                         if t.split("(")[0].split(":")[0] in eng},
        "typed_methods": {t: dict(c.most_common()) for t, c in st.typed_methods.items()
                          if t.split("(")[0].split(":")[0] in eng},
        "likely_callbacks": [{"name": m, "definitions": st.defined_methods[m]} for m in callbacks],
        "injected_globals": [{"name": n, "reads": st.global_reads[n], "other_writes": st.other_writes[n]}
                             for n in injected],
        "entry_points": entry_points,
        "shared_method_names": dict(shared.most_common()),
        "script_globals": len(set(st.global_writes)),
        "dynamic_global_access": st.dynamic_global,
        "dynamic_global_names": dict(st.dynamic_global_names),
    }
    return data


def markdown(d):
    out = [f"# Lua API scan (raw)\n", f"Files scanned: {d['files']}. Parse errors: {len(d['parse_errors'])}.",
           f"Script-defined globals: {d['script_globals']}. Dynamic `_G[...]` uses: {d['dynamic_global_access']}.\n"]
    for e in d["parse_errors"]:
        out.append(f"- parse error: {e}")
    out.append("\n## Engine globals (used, never defined by a script)\n")
    out.append("| Name | Reads | Calls | Files |\n|---|---|---|---|")
    for g in sorted(d["engine_globals"], key=lambda g: -g["reads"]):
        out.append(f"| `{g['name']}` | {g['reads']} | {g['calls']} | {g['files']} |")
    out.append("\n## Globals the engine injects (written only as `G = param` in a function)\n")
    out.append("| Name | Reads | Other writes |\n|---|---|---|")
    for g in d["injected_globals"]:
        out.append(f"| `{g['name']}` | {g['reads']} | {g['other_writes']} |")
    out.append("\n## Global script functions that no script calls or reads (engine entry points)\n")
    out.append(", ".join(f"`{n}`" for n in d["entry_points"]))
    out.append("\n## Script-defined method names also called on engine objects\n")
    out.append(", ".join(f"`{k}` {v}" for k, v in d["shared_method_names"].items()))
    out.append("\n## Fields read on engine globals\n")
    out.append("| Field | Uses |\n|---|---|")
    for f in d["engine_global_fields"]:
        out.append(f"| `{f['name']}` | {f['uses']} |")
    out.append("\n## Engine methods (called with `:`, never defined by a script)\n")
    out.append("| Method | Calls | Files | Receivers |\n|---|---|---|---|")
    for m in sorted(d["engine_methods"], key=lambda m: -m["calls"]):
        rec = ", ".join(f"{k} {v}" for k, v in m["receivers"].items())
        out.append(f"| `{m['name']}` | {m['calls']} | {m['files']} | {rec} |")
    out.append("\n## Fields on values from engine constructors\n")
    for t, fs in sorted(d["typed_fields"].items()):
        out.append(f"- `{t}`: " + ", ".join(f"`{k}` {v}" for k, v in fs.items()))
    out.append("\n## Methods on values from engine constructors\n")
    for t, ms in sorted(d["typed_methods"].items()):
        out.append(f"- `{t}`: " + ", ".join(f"`{k}` {v}" for k, v in ms.items()))
    out.append("\n## Script functions never called by a script (likely engine callbacks)\n")
    out.append(", ".join(f"`{c['name']}`" for c in d["likely_callbacks"]))
    out.append("\n## Lua standard library used\n")
    out.append(", ".join(f"`{s['name']}` {s['uses']}" for s in d["stdlib"]))
    return "\n".join(out) + "\n"


# ---------------------------------------------------------------- public docs

# Receiver labels from the scan -> class label. Labels are names that the
# scripts use. Return types are inferred from how the scripts use the result.
RECEIVER_CLASS = {
    "Board": "Board", "Game": "Game", "Pawn": "Pawn", "PAWN_FACTORY": "PAWN_FACTORY",
    "Board:GetPawn()": "Pawn", "Game:GetPawn()": "Pawn", "PAWN_FACTORY:CreatePawn()": "Pawn",
    "Board:GetZone()": "PointList", "Board:GetSize()": "Point",
}
# Script-side names that look like calls on engine objects but are not:
# "new" is the scripts' own class constructor (Pawn is also a script table).
NOT_ENGINE_METHODS = {"new"}
# Vanilla wiki page -> class label. Only these pages are used as a source.
WIKI_PAGES = {"[Vanilla]-Board.md": "Board", "[Vanilla]-Pawn.md": "Pawn",
              "[Vanilla]-SpaceDamage.md": "SpaceDamage"}


def load_wiki(wiki_dir):
    """Return {cls: {name: "documented" | "signature" | "listed"}} from the vanilla wiki pages."""
    out = {}
    for page, cls in WIKI_PAGES.items():
        path = os.path.join(wiki_dir, page)
        if not os.path.isfile(path):
            continue
        entries = {}
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
        for m in re.finditer(r"~~(\w+)~~", text):
            entries[m.group(1)] = "listed"
        for m in re.finditer(r"^## `?(\w+)`?\s*$(.*?)(?=^#{1,2} |\Z)", text, re.M | re.S):
            body = [ln.strip() for ln in m.group(2).splitlines()]
            prose = [ln for ln in body if len(ln) > 15 and not ln.startswith(("-", "|", "&nbsp;", "#"))]
            sig = [ln for ln in body if ln.startswith("-") and "`" in ln]
            entries[m.group(1)] = "documented" if prose else ("signature" if sig else "listed")
        out[cls] = entries
    return out


def api_rows(st, data, wiki):
    """One row per engine name used by the scripts, with a status from the wiki."""
    wiki_owner = collections.defaultdict(set)
    for cls, entries in wiki.items():
        for name in entries:
            wiki_owner[name].add(cls)

    def status(cls, name):
        w = wiki.get(cls, {}).get(name) if cls else None
        if w == "documented":
            return "known", "wiki"
        if w in ("signature", "listed"):
            return "partly", "wiki " + w
        return "unknown", ""

    # Globals whose call result scripts use as an object: constructors.
    ctor_names = {t[:-2] for t in list(data["typed_fields"]) + list(data["typed_methods"])
                  if t.endswith("()") and ":" not in t}
    receivers = {r for m in st.method_recv.values() for r in m}

    rows = []
    injected = {g["name"] for g in data["injected_globals"]}
    plain = [g for g in data["engine_globals"] if g["name"] not in injected]
    for g in plain + [{"name": n, "reads": st.global_reads[n], "calls": st.global_calls[n],
                       "files": len(st.global_files[n])} for n in sorted(injected)]:
        n = g["name"]
        if n in injected or (n in receivers and not g["calls"]):
            kind = "object"
            stt, src = ("known", "wiki page") if n in wiki else ("unknown", "")
        elif n in ctor_names:
            kind = "constructor"
            stt, src = ("partly", "wiki page (class)") if n in wiki else ("unknown", "")
        elif g["calls"]:
            kind, stt, src = "function", "unknown", ""
        else:
            kind = "constant" if re.fullmatch(r"[A-Z][A-Z0-9_]*", n) else "global"
            stt, src = "unknown", ""
        rows.append({"kind": kind, "class": "", "name": n, "uses": g["reads"], "files": g["files"],
                     "status": stt, "source": src})

    # Methods called on engine objects.
    names = (set(m["name"] for m in data["engine_methods"]) | set(data["shared_method_names"])) - NOT_ENGINE_METHODS
    for m in sorted(names):
        recv = st.method_recv[m]
        votes = collections.Counter()
        for r, c in recv.items():
            cls = RECEIVER_CLASS.get(r) or (r[:-2] if r.endswith("()") and r[:-2] in ctor_names else None)
            if cls:
                votes[cls] += c
        if votes:
            cls = votes.most_common(1)[0][0]
        elif len(wiki_owner.get(m, ())) == 1:
            cls = next(iter(wiki_owner[m]))
        else:
            cls = None
        stt, src = status(cls, m)
        uses = sum(recv.values()) if m not in data["shared_method_names"] else data["shared_method_names"][m]
        rows.append({"kind": "method", "class": cls or "?", "name": m, "uses": uses,
                     "files": len(st.method_files[m]), "status": stt, "source": src})

    # Fields on values made by engine constructors.
    for t, fields in data["typed_fields"].items():
        cls = RECEIVER_CLASS.get(t) or t.rstrip("()")
        for fname, c in fields.items():
            stt, src = status(cls, fname)
            rows.append({"kind": "field", "class": cls, "name": fname, "uses": c, "files": "",
                         "status": stt, "source": src})
    return rows


KINDS = ("function", "constructor", "object", "global", "constant", "method", "field")


def classified_markdown(rows):
    out = ["# Lua API, classified (raw)\n"]
    tally = collections.Counter((r["kind"], r["status"]) for r in rows)
    out.append("| Kind | known | partly | unknown |\n|---|---|---|---|")
    for kind in KINDS:
        out.append(f"| {kind} | {tally[(kind, 'known')]} | {tally[(kind, 'partly')]} | {tally[(kind, 'unknown')]} |")
    order = {k: i for i, k in enumerate(("function", "constructor", "object", "global", "method", "field", "constant"))}
    out.append("\n| Kind | Class | Name | Uses | Files | Status | Source |\n|---|---|---|---|---|---|---|")
    for r in sorted(rows, key=lambda r: (order[r["kind"]], r["class"], -r["uses"], r["name"])):
        out.append(f"| {r['kind']} | {r['class']} | `{r['name']}` | {r['uses']} | {r['files']} | "
                   f"{r['status']} | {r['source']} |")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("report")
    sub.add_parser("classify")
    p_json = sub.add_parser("json")
    p_json.add_argument("file")
    parser.add_argument("--game-path", help="game install folder (default: config/local.toml)")
    parser.add_argument("--wiki", help="clone of the ITB-ModLoader wiki (for the [Vanilla] pages)")
    args = parser.parse_args()

    game_path = args.game_path or read_config_value("game_path")
    if not game_path:
        sys.exit("No game path. Set game_path in config/local.toml or pass --game-path.")
    scripts_dir = os.path.join(game_path, SCRIPTS_RELPATH)
    if not os.path.isdir(scripts_dir):
        sys.exit(f"Cannot find the {SCRIPTS_RELPATH} folder in the game path.")

    st, files = scan(scripts_dir)
    data = build(st, files)
    if args.command == "classify":
        wiki = load_wiki(args.wiki) if args.wiki else {}
        sys.stdout.write(classified_markdown(api_rows(st, data, wiki)))
        return
    if args.command == "json":
        out = os.path.abspath(args.file)
        if out.startswith(REPO_ROOT + os.sep):
            sys.exit("Write the JSON outside the repository (it lists script file names).")
        with open(out, "w", encoding="utf-8") as f:
            json.dump(data, f, indent=1, sort_keys=True)
        print(f"Wrote {out}")
    else:
        sys.stdout.write(markdown(data))


if __name__ == "__main__":
    main()
