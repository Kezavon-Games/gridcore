#!/usr/bin/env python3
"""Phase 2: write the engine API file for the script layer's logging stubs.

Names come from a scan of the user's scripts (luaapi.py, spike 0.2): every
global that the scripts call but do not define becomes a function stub.
Constant values come from a recorder log ('constants' event: values measured
in the real game). The file lists names and numbers only, but it is derived
from the user's install, so it must stay outside the repository.

Output lines:
    function NAME
    number NAME VALUE
    boolean NAME 0|1
    point NAME X Y          (needs an engine Point; the loader skips it until then)

Usage:
    python3 tools/convert/engineapi.py OUT_FILE RECORDER_LOG [--game-path DIR]
"""

import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import luaapi  # noqa: E402

CONST_RE = re.compile(r"^[A-Z][A-Z0-9_]*$")


def constants_from_log(path):
    if path.endswith(".txt"):
        return constants_from_text(path)
    with open(path, encoding="utf-8") as f:
        for line in f:
            ev = json.loads(line)
            if ev.get("ev") == "constants":
                return ev["values"]
    return {}


def constants_from_text(path):
    """engine_constants.txt: the lines of the output file."""
    out = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            w = line.split()
            if w and w[0] == "boolean":
                out[w[1]] = w[2] == "1"
            elif w and w[0] == "point":
                out[w[1]] = [int(w[2]), int(w[3])]
            elif w and w[0] == "number":
                out[w[1]] = float(w[2]) if "." in w[2] else int(w[2])
    return out


def api_lines(data, constants):
    """data: luaapi.build() result. Returns (lines, counts)."""
    lines, counts = [], {"function": 0, "number": 0, "boolean": 0, "point": 0, "unknown": 0}
    for g in sorted(data["engine_globals"], key=lambda g: g["name"]):
        name = g["name"]
        if g["calls"] > 0:
            lines.append(f"function {name}")
            counts["function"] += 1
        elif CONST_RE.match(name):
            v = constants.get(name)
            if isinstance(v, bool):
                lines.append(f"boolean {name} {int(v)}")
                counts["boolean"] += 1
            elif isinstance(v, (int, float)):
                lines.append(f"number {name} {v}")
                counts["number"] += 1
            elif isinstance(v, list) and len(v) == 2:
                lines.append(f"point {name} {v[0]} {v[1]}")
                counts["point"] += 1
            else:
                counts["unknown"] += 1  # nil in the game, userdata, or not recorded
    return lines, counts


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("log", nargs="?", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "engine_constants.txt"),
                    help="recorder log with a 'constants' event (default: engine_constants.txt)")
    ap.add_argument("--game-path")
    args = ap.parse_args(argv)
    out = os.path.abspath(args.out)
    if out.startswith(luaapi.REPO_ROOT + os.sep):
        sys.exit("Write the API file outside the repository (it is derived from the user's install).")
    game = args.game_path or luaapi.read_config_value("game_path")
    if not game:
        sys.exit("No game path. Set game_path in config/local.toml or pass --game-path.")
    st, files = luaapi.scan(os.path.join(game, luaapi.SCRIPTS_RELPATH))
    lines, counts = api_lines(luaapi.build(st, files), constants_from_log(args.log))
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# gridcore engine API for logging stubs (generated; do not commit)\n")
        f.write("\n".join(lines) + "\n")
    print(f"Wrote {out}: " + ", ".join(f"{v} {k}" for k, v in counts.items()))


if __name__ == "__main__":
    main()
