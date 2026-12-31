#!/usr/bin/env python3
"""Spike 0.4: convert sounds from the FMOD .bank files to OGG.

Needs two PC tools (approved by the tester, see docs/build.md):
    vgmstream-cli   decodes FSB5 Vorbis to WAV
    oggenc          (vorbis-tools) encodes WAV to OGG at device settings

Commands:
    info BANK          list the sounds in one bank: index, rate, channels,
                       length, loop. Prints no sound names.
    convert BANK N     convert sound N (1-based) of BANK to OGG.
    sample             convert music.bank sound 1 and sfx.bank sound 1.
    all                convert every sound in every bank and print totals.

Output goes to <work_path>/audio/<bank>/<NNN>.ogg (outside the repository).

Usage:
    python3 tools/convert/audio.py info music.bank
    python3 tools/convert/audio.py sample
"""

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CONFIG_PATH = os.environ.get("GRIDCORE_CONFIG") or os.path.join(REPO_ROOT, "config", "local.toml")  # another one: make_pack.py
RESOURCES_RELPATH = "resources"

# Spike settings, not final. Music streams from the SD card; sfx must stay small.
PROFILES = {
    "music": {"rate": 32000, "mono": False, "quality": 2},
    "sfx": {"rate": 22050, "mono": True, "quality": 2},
}
SAMPLE_JOBS = [("music.bank", 1, "music"), ("sfx.bank", 1, "sfx")]
ALL_BANKS = [("music.bank", "music"), ("ambience.bank", "music"),
             ("sfx.bank", "sfx"), ("Master Bank.bank", "sfx")]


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


def find_tool(config_key, name):
    path = read_config_value(config_key) or shutil.which(name)
    if not path or not os.path.isfile(path):
        sys.exit(f"Cannot find {name}. Install it or set {config_key} in config/local.toml.")
    return path


def stream_info(vgmstream, bank_path, index):
    out = subprocess.run([vgmstream, "-I", "-m", "-s", str(index), bank_path],
                         capture_output=True, text=True)
    # vgmstream prints the JSON on one line; other lines are log messages.
    for line in out.stdout.splitlines():
        if line.startswith("{"):
            return json.loads(line)
    sys.exit(f"vgmstream could not read sound {index} of {os.path.basename(bank_path)}.")


def describe(info):
    seconds = info["numberOfSamples"] / info["sampleRate"]
    loop = "loop" if info.get("loopingInfo") else ""
    return f"{info['sampleRate']} Hz {info['channels']} ch {seconds:7.1f} s {loop}"


def convert(vgmstream, oggenc, bank_path, index, profile, out_path):
    """Decode one sound to WAV, then encode it to OGG with the profile settings."""
    settings = PROFILES[profile]
    with tempfile.TemporaryDirectory() as tmp:
        wav = os.path.join(tmp, "sound.wav")
        # -i: play the sound once and ignore loop points; the engine handles loops.
        subprocess.run([vgmstream, "-i", "-s", str(index), "-o", wav, bank_path],
                       check=True, capture_output=True)
        cmd = [oggenc, "-Q", "-s", "1", "-q", str(settings["quality"]), "--resample", str(settings["rate"])]
        if settings["mono"] and stream_info(vgmstream, bank_path, index)["channels"] == 2:
            cmd.append("--downmix")
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        subprocess.run(cmd + ["-o", out_path, wav], check=True, capture_output=True)


def convert_all(vgmstream, oggenc, bank_path, out_root):
    grand_count = grand_bytes = grand_failed = 0
    for name, profile in ALL_BANKS:
        path = bank_path(name)
        total = stream_info(vgmstream, path, 1)["streamInfo"]["total"] or 1
        out_dir = os.path.join(out_root, os.path.splitext(name)[0])
        failed, size = [], 0

        def one(i):
            out = os.path.join(out_dir, f"{i:03}.ogg")
            try:
                convert(vgmstream, oggenc, path, i, profile, out)
                return i, os.path.getsize(out)
            except subprocess.CalledProcessError:
                return i, None

        with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
            for i, n in ex.map(one, range(1, total + 1)):
                if n is None:
                    failed.append(i)
                size += n or 0
        print(f"{name}: {total - len(failed)}/{total} converted, {size / 1048576:.1f} MB ({profile} profile)")
        if failed:
            print(f"  Failed sounds: {failed[:20]}")
        grand_count += total
        grand_bytes += size
        grand_failed += len(failed)
    print(f"Total: {grand_count - grand_failed}/{grand_count} converted, "
          f"{grand_failed} failed, {grand_bytes / 1048576:.1f} MB")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    p_info = sub.add_parser("info")
    p_info.add_argument("bank")
    p_conv = sub.add_parser("convert")
    p_conv.add_argument("bank")
    p_conv.add_argument("index", type=int)
    p_conv.add_argument("--profile", choices=PROFILES, default="sfx")
    sub.add_parser("sample")
    sub.add_parser("all")
    parser.add_argument("--game-path", help="game install folder (default: config/local.toml)")
    parser.add_argument("--work-path", help="output folder (default: config/local.toml)")
    args = parser.parse_args()

    game_path = args.game_path or read_config_value("game_path")
    if not game_path:
        sys.exit("No game path. Set game_path in config/local.toml or pass --game-path.")
    res_dir = os.path.join(game_path, RESOURCES_RELPATH)
    vgmstream = find_tool("vgmstream_path", "vgmstream-cli")

    def bank_path(name):
        path = os.path.join(res_dir, name)
        if not os.path.isfile(path):
            sys.exit(f"Cannot find {name} in the game's {RESOURCES_RELPATH} folder.")
        return path

    if args.command == "info":
        path = bank_path(args.bank)
        # A file with a single sound reports total 0.
        total = stream_info(vgmstream, path, 1)["streamInfo"]["total"] or 1
        print(f"# {args.bank}: {total} sounds")
        for i in range(1, total + 1):
            print(f"{i:4}  {describe(stream_info(vgmstream, path, i))}")
        return

    oggenc = find_tool("oggenc_path", "oggenc")
    work_path = args.work_path or read_config_value("work_path")
    if not work_path:
        sys.exit("No work path. Set work_path in config/local.toml or pass --work-path.")
    out_root = os.path.abspath(os.path.join(work_path, "audio"))
    if out_root.startswith(REPO_ROOT + os.sep):
        sys.exit("The work path is inside the repository. Choose a folder outside it.")

    if args.command == "all":
        convert_all(vgmstream, oggenc, bank_path, out_root)
        return

    jobs = SAMPLE_JOBS if args.command == "sample" else [(args.bank, args.index, args.profile)]
    for name, index, profile in jobs:
        path = bank_path(name)
        info = stream_info(vgmstream, path, index)
        out = os.path.join(out_root, os.path.splitext(name)[0], f"{index:03}.ogg")
        convert(vgmstream, oggenc, path, index, profile, out)
        s = PROFILES[profile]
        print(f"{name} #{index}: in {describe(info).strip()}")
        print(f"  -> {out}")
        print(f"     {s['rate']} Hz {'mono' if s['mono'] else 'stereo'} q{s['quality']}, "
              f"{os.path.getsize(out) / 1024:.0f} KB")


if __name__ == "__main__":
    main()
