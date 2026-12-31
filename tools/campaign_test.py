#!/usr/bin/env python3
"""A whole campaign, headless, on the user's own game scripts (2026-12-21).

Runs gridcore_campaign_run (script/gs_campaign_run.c) with our simple player
and --keep-going from a new game to the final battle, for a few seeds. It
fails when a mission fails to run, when the campaign stops before the final
battle, or when the run crashes or takes too long. It does not test how well
the player plays (--keep-going: a grid at 0 plays on).

The game's scripts are outside the repository (config/local.toml work_path,
or GRIDCORE_STAGE): without them the test shows as Skipped (exit 77).

    python3 tools/campaign_test.py [--seeds 3,7,11]
"""
import argparse
import concurrent.futures
import os
import re
import resource
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MEMORY_CAP = 4 << 30  # an earlier runaway run used up the PC's memory (WSL closed)
TIMEOUT_S = 900


def work_path():
    try:
        for line in open(os.path.join(REPO, "config", "local.toml"), encoding="utf-8"):
            m = re.match(r'\s*work_path\s*=\s*"(.*)"', line)
            if m:
                return m.group(1)
    except OSError:
        pass
    return None


def find_runner():
    """The runner without sanitizers (AddressSanitizer refuses a memory cap)."""
    env = os.environ.get("GRIDCORE_CAMPAIGN_RUN")
    if env:
        return env
    for preset in ("desktop-debug", "desktop-release", "desktop-asan"):
        p = os.path.join(REPO, "build", preset, "script", "gridcore_campaign_run")
        if os.path.isfile(p):
            return p
    return None


def check(text):
    """Problems in one run's output ([] when it reached the final battle)."""
    bad = []
    m = re.search(r"^played (\d+) missions, (\d+) failed", text, re.M)
    if not m:
        bad.append("no summary line (crash or early stop)")
    elif int(m.group(2)) > 0:
        bad.append("%s of %s missions failed" % (m.group(2), m.group(1)))
    if not re.search(r"^final Mission_Final", text, re.M):
        bad.append("the final battle was not reached")
    m = re.search(r"^script errors: (\d+)", text, re.M)
    if m and int(m.group(1)):
        bad.append("%s script errors" % m.group(1))
    if re.search(r"^load error", text, re.M):
        bad.append("load error")
    return bad


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--seeds", default="3,7,11")
    a = ap.parse_args(argv)
    w = work_path()
    stage = os.environ.get("GRIDCORE_STAGE") or (
        w and os.path.join(w, "sdcard_g7_play", "Roms", "PORTS", "Games", "gridcore", "pack"))
    runner = find_runner()
    for what, ok in (("game scripts", bool(stage) and os.path.isdir(os.path.join(stage, "game"))),
                     ("engine api file", bool(stage) and os.path.isfile(os.path.join(stage, "engine_api.txt"))),
                     ("campaign runner (build desktop-debug)", bool(runner))):
        if not ok:
            print("campaign: SKIPPED (no %s). This is not a pass." % what)
            return 77

    def cap():
        resource.setrlimit(resource.RLIMIT_AS, (MEMORY_CAP, MEMORY_CAP))

    def run(seed):
        cmd = [runner, "--player", "--keep-going", "--api", os.path.join(stage, "engine_api.txt"),
               "--seed", seed, os.path.join(stage, "game") + "/", "new"]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True, timeout=TIMEOUT_S, preexec_fn=cap)
            return r.stdout + r.stderr, r.returncode
        except subprocess.TimeoutExpired:
            return "", "timeout"

    seeds = [s for s in a.seeds.split(",") if s]
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(3) as pool:  # side by side: each seed is its own process
        results = list(pool.map(run, seeds))
    for seed, (text, code) in zip(seeds, results):
        bad = check(text) + ([] if code == 0 else ["exit %s" % code])
        m = re.search(r"^played (\d+) missions", text, re.M)
        print("campaign seed %s: %s missions, %s" % (seed, m.group(1) if m else "?", "; ".join(bad) or "final battle reached"))
        if bad:
            failed += 1
            print("\n".join(text.splitlines()[-15:]))
    print("campaign: %s" % ("FAILED" if failed else "passed"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
