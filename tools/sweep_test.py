#!/usr/bin/env python3
"""Random battles on the user's own game scripts (script/gs_sweep.c).

Runs gridcore_script_sweep a few times side by side, with fixed seeds. It
fails on a script error, an enemy attack that did not run, an impossible
state, or a crash. One battle again, alone: the runner with --battles 1 and
the seed that the line "at: seed N" shows.

The game's scripts are outside the repository (config/local.toml work_path,
or GRIDCORE_STAGE): without them the test shows as Skipped (exit 77).

    python3 tools/sweep_test.py [--runs 4] [--battles 60] [--seed 1]
"""
import argparse
import concurrent.futures
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from campaign_test import REPO, work_path  # noqa: E402

TIMEOUT_S = 500


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", type=int, default=4)
    ap.add_argument("--battles", type=int, default=60)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args(argv)
    w = work_path()
    stage = os.environ.get("GRIDCORE_STAGE") or (
        w and os.path.join(w, "sdcard_g7_play", "Roms", "PORTS", "Games", "gridcore", "pack"))
    build = os.environ.get("GRIDCORE_BUILD") or os.path.join(REPO, "build", "desktop-debug")
    runner = os.path.join(build, "script", "gridcore_script_sweep")
    for what, ok in (("game scripts", bool(stage) and os.path.isdir(os.path.join(stage, "game"))),
                     ("engine api file", bool(stage) and os.path.isfile(os.path.join(stage, "engine_api.txt"))),
                     ("runner gridcore_script_sweep", os.path.isfile(runner))):
        if not ok:
            print("sweep: SKIPPED (no %s). This is not a pass." % what)
            return 77

    def run(i):
        cmd = [runner, "--api", os.path.join(stage, "engine_api.txt"), "--battles", str(a.battles),
               "--seed", str(a.seed + i * 100000), os.path.join(stage, "game") + "/"]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=TIMEOUT_S)
            return r.stdout, r.stderr, r.returncode
        except subprocess.TimeoutExpired:
            return "", "", "timeout"

    with concurrent.futures.ThreadPoolExecutor(a.runs) as pool:
        results = list(pool.map(run, range(a.runs)))
    failed = 0
    for i, (out, err, code) in enumerate(results):
        last = [s for s in out.splitlines() if s.startswith("sweep")]
        print("run %d: exit %s; %s" % (i, code, "; ".join(last) or "no summary line"))
        if code != 0 or len(last) < 2:
            failed += 1
            print("\n".join(out.splitlines()[-20:] + err.splitlines()[-20:]))
    print("sweep: %s" % ("FAILED" if failed else "passed"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
