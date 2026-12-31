#!/usr/bin/env python3
"""Everything that the engine needs from the player's own copy of the game, in one run.

  make_pack.py GAME_DIR OUT_DIR [--work DIR] [--tools DIR] [--english] [--jobs N]

GAME_DIR: the folder with Breach.exe (Steam or GOG, Windows version). It is only
read. OUT_DIR becomes the folder pack/ beside the engine on the card. DIR of --work
holds what is made on the way (about 1 GB; default OUT_DIR + ".work", taken away at
the end). DIR of --tools holds gridcore_script_probe, gridcore_pack_make and
gridcore_viewer for this PC (default: build/desktop-debug). Sounds need vgmstream-cli and oggenc.

The files hold the game's art and sounds: for the player's own use, never to be
passed on, never in the repository.
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
NEEDED = ("resources/resource.dat", "resources/sfx.bank", "resources/music.bank", "resources/Master Bank.strings.bank",
          "scripts/scripts.lua", "scripts/color_map.lua", "scripts/advanced", "maps")


def problem(game):
    """Why this folder is not the game, or None."""
    if not os.path.isdir(game):
        return "There is no folder %s" % game
    missing = [n for n in NEEDED if not os.path.exists(os.path.join(game, n))]
    if not missing:
        return None
    if missing == ["scripts/advanced"]:
        return "This copy is older than the Advanced Edition (version 1.2). Update the game first."
    return "This is not the folder of Into the Breach: %s is missing." % missing[0]


def copy_scripts(game, dst):
    """scripts/ and maps/ without mods (the mod loader, this project's recorder)."""
    def mods(_, names):
        return [n for n in names if n.startswith(("modloader", "gridcore")) or n == "mods"]
    for d in ("scripts", "maps"):
        shutil.copytree(os.path.join(game, d), os.path.join(dst, d), ignore=mods, dirs_exist_ok=True)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game")
    ap.add_argument("out")
    ap.add_argument("--work")
    ap.add_argument("--tools", default=os.path.join(ROOT, "build", "desktop-debug"))
    ap.add_argument("--english", action="store_true", help="no other languages")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--keep", action="store_true", help="keep the work folder")
    a = ap.parse_args(argv)
    game, out = os.path.abspath(a.game), os.path.abspath(a.out)
    work = os.path.abspath(a.work or out + ".work")
    why = problem(game)
    if why:
        sys.exit(why)
    if '"' in game + work:
        sys.exit('A folder name with " in it cannot be used.')
    for d in (out, work):
        if d == ROOT or (d + os.sep).startswith(game + os.sep):
            sys.exit("Choose another folder than the game's or the repository's: %s" % d)
        if os.path.isdir(d) and os.listdir(d):
            sys.exit("This folder is not empty: %s" % d)  # nothing of the player's is written over or taken away

    def tool(name):
        for p in (name, os.path.join("script", name), os.path.join("platform", name)):
            p = os.path.join(a.tools, p)
            if os.path.isfile(p):
                return p
        sys.exit("Cannot find %s in %s (build it first)" % (name, a.tools))
    probe, pictures, viewer = tool("gridcore_script_probe"), tool("gridcore_pack_make"), tool("gridcore_viewer")
    os.makedirs(out)
    os.makedirs(os.path.join(work, "pack"))
    config = os.path.join(work, "local.toml")
    with open(config, "w", encoding="utf-8") as f:
        f.write('game_path = "%s"\nwork_path = "%s"\n' % (game, work))
    env = dict(os.environ, GRIDCORE_CONFIG=config, PYTHONDONTWRITEBYTECODE="1")
    t0 = time.time()

    def run(what, cmd, stdout=None):
        """One step; its own words go to the log, a fault ends the run."""
        t = time.time()
        r = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        with open(os.path.join(work, "log.txt"), "ab") as f:
            f.write(("== %s\n" % what).encode() + (b"" if stdout else r.stdout) + r.stderr)
        if r.returncode:
            raise RuntimeError("%s failed:\n%s" % (what, (r.stderr or r.stdout).decode("utf-8", "replace")[-1500:]))
        if stdout:
            with open(stdout, "wb") as f:
                f.write(r.stdout)
        print("%-28s %5.1f s" % (what, time.time() - t), flush=True)

    def py(script, *args):
        return [sys.executable, os.path.join(HERE, script), *args]

    stage = os.path.join(out, "game")
    api = os.path.join(out, "engine_api.txt")
    probes = {k: os.path.join(work, "probe_%s.txt" % k) for k in ("locations", "anims", "pawns")}
    copy_scripts(game, stage)
    try:
        run("Art", py("resdat.py", "extract"))
        run("Names of the engine", py("engineapi.py", api, "--game-path", stage))
        for k, p in probes.items():
            run("Scripts: " + k, [probe, stage, "--api", api, "--" + k], p)
        with concurrent.futures.ThreadPoolExecutor(max(1, a.jobs)) as ex:
            jobs = [ex.submit(run, "Sounds", py("audio.py", "all"))]
            if not a.english:
                jobs.append(ex.submit(run, "Letters", py("langfont.py", game, work, os.path.join(out, "lang"))))
            jobs.append(ex.submit(run, "Pictures", [pictures, game, out, probes["locations"], probes["anims"], probes["pawns"]]))
            for j in jobs:
                j.result()
        run("Sound pack and music", py("sound_map.py", "--pack", os.path.join(out, "sfx.pak"), "--music-dir", os.path.join(out, "music")))
        shutil.copyfile(os.path.join(work, "audio", "music", "001.ogg"), os.path.join(out, "music.ogg"))
        tips = ["--stage", out, "--viewer", viewer, "--out", os.path.join(out, "tips"),
                "--pack", os.path.join(out, "islands.pak"), "--jobs", str(a.jobs)]
        run("Weapon previews", py("tips.py", *tips))
        if not a.english:
            run("Weapon previews, languages", py("tips.py", "--languages", *tips))
    except (RuntimeError, OSError) as e:
        sys.exit("%s\nThe log: %s" % (e, os.path.join(work, "log.txt")))
    with open(os.path.join(out, "tileset.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("grass\n")
    open(os.path.join(out, "campaign.on"), "w").close()
    if not a.keep:
        shutil.rmtree(work)  # made by this run: it was empty or not there
    n = sum(len(f) for _, _, f in os.walk(out))
    print("Done: %d files in %s, %.0f s" % (n, out, time.time() - t0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
