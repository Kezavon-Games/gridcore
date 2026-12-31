#!/usr/bin/env python3
"""Make every player weapon's tip animation on the PC (tester 2026-12-03:
"they also need to load much faster"; a tip made on the device took about
6 s and some froze it): our desktop viewer's --tip-board run for each weapon
of the game's weapon scripts, the files into <work_path>/pack/tips/
(WEAPON.gct, GCT1). The card gets that folder as pack/tips/; the device
only reads them.

The files hold pictures made from the game's art: keep them outside the
repository, as the packs.

Usage: tips.py [--pack PAK] [--only NAME,NAME] [--jobs N]
"""
import argparse
import concurrent.futures
import os
import re
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
from audio import read_config_value  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
VIEWER = os.path.join(ROOT, "build", "desktop-debug", "platform", "gridcore_viewer")  # the preset every session builds
FILES = ("weapons_prime.lua", "weapons_brute.lua", "weapons_ranged.lua", "weapons_science.lua",
         "weapons_deploy.lua", "weapons_support.lua", "weapons_passive.lua")


def weapon_ids(scripts):
    """The weapon tables the player's weapon scripts define (upgrades too)."""
    ids = set()
    paths = [os.path.join(scripts, f) for f in FILES]
    adv = os.path.join(scripts, "advanced")
    if os.path.isdir(adv):
        paths += [os.path.join(adv, f) for f in sorted(os.listdir(adv)) if f.startswith("weapons_") and f.endswith(".lua") or f == "ae_weapons.lua"]
    for p in paths:
        if os.path.isfile(p):
            text = open(p, encoding="utf-8", errors="replace").read()
            ids |= set(re.findall(r"^([A-Z][A-Za-z0-9_]*)\s*=\s*[A-Za-z0-9_]+:new", text, re.M))
    # unit types and helper tables of the same files are no weapons
    return sorted(w for w in ids if not re.match(r"Deploy(Unit)?_|SGenerator", w) and "_Tip" not in w)


def unit_weapon_ids(scripts):
    """The weapons of the units that are no mechs and the Psions' Tooltip
    tables: the panel beside the UNIT STATUS window (L1 held; 2026-12-25)."""
    ids, made = set(), set()
    for root, _, files in os.walk(scripts):
        for f in files:
            if f.endswith(".lua"):
                text = open(os.path.join(root, f), encoding="utf-8", errors="replace").read()
                made |= set(re.findall(r"^([A-Z]\w*_(?:A|B|AB))\s*=\s*\w+:new", text, re.M))
                for lst in re.findall(r"SkillList\s*=\s*\{([^}]*)\}", text):
                    ids |= set(re.findall(r'"(\w+)"', lst))
                ids |= set(re.findall(r'Tooltip\s*=\s*"(\w+)"', text))
    return ids | {w for w in made if re.sub(r"_(A|B|AB)$", "", w) in ids}  # the Secret Squad's upgrades (Vek_Hornet_A, ...)


PAGES = ("Page_Push", "Page_Damage", "Page_Both")  # the columns of the tutorial's page Weapon Effects
PIC_W, PIC_H, KEY, COL_W = 320, 240, 0x0821, 106  # END_W, END_H, END_KEY, TIP_PAGE_W of main_viewer.c


def gct_read(path):
    """The frames of a GCT1 file, as lists of RGB565 values."""
    data = open(path, "rb").read()
    head, body = data.split(b"\n", 1)
    _, step, n, _ = head.split()
    pos, cur, out = 0, [KEY] * (PIC_W * PIC_H), []
    for _ in range(int(n)):
        i = 0
        while True:
            skip = struct.unpack_from("<I", body, pos)[0]
            pos += 4
            if skip == 0xFFFFFFFF:
                break
            cnt = struct.unpack_from("<I", body, pos)[0]
            words = struct.unpack_from("<%dH" % cnt, body, pos + 4)
            pos += 4 + 2 * cnt
            i += skip
            for w in words:
                cur[i] ^= w
                i += 1
        out.append(list(cur))
    return int(step), out


def gct_write(path, step, frames):
    body, prev = bytearray(), [KEY] * (PIC_W * PIC_H)
    for f in frames:
        i, last, n = 0, 0, len(f)
        while i < n:
            if f[i] == prev[i]:
                i += 1
                continue
            j = i
            while j < n and f[j] != prev[j]:
                j += 1
            body += struct.pack("<II", i - last, j - i)
            body += struct.pack("<%dH" % (j - i), *(a ^ b for a, b in zip(f[i:j], prev[i:j])))
            i = last = j
        body += struct.pack("<I", 0xFFFFFFFF)
        prev = f
    with open(path, "wb") as fh:
        fh.write(b"GCT1 %d %d %d\n" % (step, len(frames), len(body)) + body)


def join_pages(out):
    """Page_Weapons.gct: the three columns side by side, in step."""
    parts = [gct_read(os.path.join(out, p + ".gct")) for p in PAGES]
    n = min(len(p[1]) for p in parts)
    frames = []
    for k in range(1, n):  # the first: the still board
        f = [KEY] * (PIC_W * PIC_H)
        for c, (_, fr) in enumerate(parts):
            x0 = (PIC_W - COL_W) // 2
            for y in range(PIC_H):
                f[y * PIC_W + c * COL_W:y * PIC_W + (c + 1) * COL_W] = fr[k][y * PIC_W + x0:y * PIC_W + x0 + COL_W]
        frames.append(f)
    gct_write(os.path.join(out, "Page_Weapons.gct"), parts[0][0], frames)
    for p in PAGES:
        os.remove(os.path.join(out, p + ".gct"))
    return n


def language_names():
    """The languages of present/pr_lang.c but English, by their names in the game's text files."""
    src = open(os.path.join(ROOT, "present", "pr_lang.c"), encoding="utf-8").read()
    return [n for n in re.findall(r'\[PR_LANG_\w+\] = \{ "(\w+)",', src) if n != "English"]


def languages(args, out):
    """The previews whose picture has words (UNIT REPAIRED, POWER LOST ...) once more for each
    language. The first language records all: what differs from the English file has words."""
    names, only, bad = language_names(), None, 0
    for lang in names:
        d = os.path.join(out, lang)
        a = ["--language", lang, "--jobs", str(args.jobs)] + (["--pack", args.pack] if args.pack else [])
        for k in ("stage", "viewer", "out"):
            a += ["--" + k, getattr(args, k)] if getattr(args, k) else []
        bad |= main(a + (["--only", ",".join(only)] if only is not None else []))
        keep = []
        for f in sorted(os.listdir(d)):
            with open(os.path.join(d, f), "rb") as x, open(os.path.join(out, f), "rb") as y:
                same = x.read() == y.read()
            if same:
                os.remove(os.path.join(d, f))
            else:
                keep.append(f[:-4])
        if only is None:
            only = [k for k in keep if k != "Page_Weapons"] + (list(PAGES) if "Page_Weapons" in keep else [])
        print("%s: %d previews with words" % (lang, len(keep)), flush=True)
    return bad


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack")
    ap.add_argument("--only")
    ap.add_argument("--stage", help="the folder with game/ and engine_api.txt")
    ap.add_argument("--viewer", help="the desktop viewer (default: build/desktop-debug)")
    ap.add_argument("--out", help="the folder of the previews (default: <work_path>/pack/tips)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--languages", action="store_true",
                    help="after the English files: tips/<language>/, only the previews with words in the picture")
    ap.add_argument("--language", help="one language's previews into tips/<language>/ (a name of present/pr_lang.c)")
    args = ap.parse_args(argv)
    work, game_path = read_config_value("work_path"), read_config_value("game_path")
    if not work or not game_path:
        print("config/local.toml: work_path and game_path needed")
        return 1
    stage = args.stage or os.path.join(work, "sdcard_g7_play", "Roms", "PORTS", "Games", "gridcore", "pack")
    game, api = os.path.join(stage, "game"), os.path.join(stage, "engine_api.txt")
    pak = args.pack or os.path.join(work, "pack", "islands.pak")
    viewer = args.viewer or VIEWER
    out = args.out or os.path.join(work, "pack", "tips")
    os.makedirs(out, exist_ok=True)
    if args.languages:
        return languages(args, out)
    if args.language:
        out = os.path.join(out, args.language)
        os.makedirs(out, exist_ok=True)
    scripts = os.path.join(game_path, "scripts")
    ids = args.only.split(",") if args.only else sorted(set(weapon_ids(scripts)) | unit_weapon_ids(scripts)) + list(PAGES)

    def one(w):
        dst = os.path.join(out, w + ".gct")
        tmp = dst + ".tmp"
        cmd = [viewer, pak, "-", "grass", "--game", game, "--api", api, "--fresh", "Mission_Survive", "--fresh-seed", "1",
               "--fresh-auto", "--no-banner", "--tip-board", w, tmp]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True, timeout=60,
                               env=dict(os.environ, GRIDCORE_LANGUAGE=args.language or "English"))
        except subprocess.TimeoutExpired:
            return w, "timeout"
        if r.returncode == 0 and os.path.isfile(tmp):
            os.replace(tmp, dst)
            return w, "ok"
        if os.path.isfile(tmp):
            os.remove(tmp)
        return w, "none" if "no TipImage" in r.stdout else "failed %d" % r.returncode

    counts = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for w, res in ex.map(one, ids):
            key = res.split()[0]
            counts[key] = counts.get(key, 0) + 1
            if key not in ("ok", "none"):
                print(w, res)
    if all(os.path.isfile(os.path.join(out, p + ".gct")) for p in PAGES):
        print("Page_Weapons: %d frames" % join_pages(out))
    size = sum(os.path.getsize(os.path.join(out, f)) for f in os.listdir(out) if f.endswith(".gct"))
    print("tips: %d weapons; %s; %d files, %.1f MB in <work_path>/pack/tips" %
          (len(ids), ", ".join("%s %d" % kv for kv in sorted(counts.items())),
           len([f for f in os.listdir(out) if f.endswith(".gct")]), size / 1e6))
    return 0 if not any(k not in ("ok", "none") for k in counts) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
