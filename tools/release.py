#!/usr/bin/env python3
"""The download for the players: what goes on the card, without any game data.

  release.py OUT_DIR miyoo|rocknix [--zip]

OUT_DIR must be outside the repository; it gets one folder a device, with --zip also one
archive. The programs come from build/miyoo-release or build/aarch64-release (build them
first). Every file is named here: nothing else can get into a release.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
# our own text files that the first start reads (install/in_setup.h)
PACK = {"engine_api.txt": "tools/convert/engine_constants.txt", "sound_measured.txt": "tools/convert/sound_measured.txt",
        "own_words.txt": "present/pr_words.c"}
TEXTS = {"tileset.txt": "grass\n", "campaign.on": ""}
LICENSES = {"LICENSE": "LICENSE", "LICENSE-Lua.txt": "third_party/lua-5.1.5/COPYRIGHT",
            "LICENSE-libvorbis.txt": "install/LICENSE-libvorbis.txt"}
DEVICES = {
    "miyoo": {
        "device": "the Miyoo Mini (OnionOS)", "top": "Roms", "place": "Roms/PORTS/Games/gridcore/",
        "before": "0. Only once, on the Miyoo: Apps, Package Manager, switch on \"Ports Collection\".\n   It needs OnionOS 4.1 or newer.\n",
        "start": "On the Miyoo go to Ports, start \"~Import ports\" (only once), then \"Into The Breach\".",
        "strip": "~/opt/miyoomini-toolchain/bin/arm-linux-gnueabihf-strip",
        "dir": "Roms/PORTS/Games/gridcore", "build": "build/miyoo-release/platform/",
        "programs": ("gridcore_viewer_sdl12", "gridcore_setup_sdl12"),
        "files": {"Roms/PORTS/Games/gridcore/run.sh": "platform/onion/run.sh",
                  "Roms/PORTS/Shortcuts/Into The Breach.port": "platform/onion/Into The Breach.port"}},
    "rocknix": {
        "device": "64-bit handhelds (ROCKNIX)", "top": "roms", "place": "roms/ports/gridcore/", "before": "",
        "start": "Start \"Into The Breach\" in Ports.",
        "strip": "~/opt/aarch64/toolchain/bin/aarch64-none-linux-gnu-strip",
        "dir": "roms/ports/gridcore", "build": "build/aarch64-release/platform/",
        "programs": ("gridcore_viewer", "gridcore_setup", "gridcore_screen"),
        "files": {"roms/ports/gridcore/run": "platform/onion/run.sh", "roms/ports/Into The Breach.sh": "platform/portmaster/Into The Breach.sh"}},
}


def version():
    with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
        return re.search(r"^project\(gridcore VERSION ([\d.]+)", f.read(), re.M).group(1)


def build(out, name):
    d = DEVICES[name]
    top = os.path.join(out, name)
    if os.path.exists(top):
        sys.exit("%s is there already" % top)
    base = os.path.join(top, *d["dir"].split("/"))
    os.makedirs(os.path.join(base, "pack"))
    for to, src in list(d["files"].items()) + [(d["dir"] + "/pack/" + k, v) for k, v in PACK.items()] + \
            [(d["dir"] + "/" + k, v) for k, v in LICENSES.items()]:
        path = os.path.join(top, *to.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        shutil.copyfile(os.path.join(ROOT, src), path)
    for k, t in TEXTS.items():
        with open(os.path.join(base, "pack", k), "w", newline="\n") as f:
            f.write(t)
    for p in d["programs"]:
        subprocess.run([os.path.expanduser(d["strip"]), "-o", os.path.join(base, p), os.path.join(ROOT, d["build"], p)], check=True)
        os.chmod(os.path.join(base, p), 0o755)
    with open(os.path.join(ROOT, "platform", "README-player.txt"), encoding="ascii") as f:
        t = f.read()
    for k in ("device", "top", "place", "before", "start"):
        t = t.replace("@%s@" % k.upper() + ("" if d[k] else "\n"), d[k])
    t = t.replace("@VERSION@", version())
    with open(os.path.join(top, "README.txt"), "w", newline="\r\n") as f:
        f.write(t)
    return top


def files_of(top):
    return sorted(os.path.relpath(os.path.join(r, f), top).replace(os.sep, "/") for r, _, fs in os.walk(top) for f in fs)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("device", choices=sorted(DEVICES))
    ap.add_argument("--zip", action="store_true")
    a = ap.parse_args(argv)
    out = os.path.abspath(a.out)
    if (out + os.sep).startswith(ROOT + os.sep):
        sys.exit("OUT_DIR is inside the repository")
    top = build(out, a.device)
    names = files_of(top)
    print("\n".join("%9d %s" % (os.path.getsize(os.path.join(top, n)), n) for n in names))
    if a.zip:
        arc = os.path.join(out, "gridcore-%s-%s.zip" % (version(), a.device))
        with zipfile.ZipFile(arc, "w", zipfile.ZIP_DEFLATED) as z:
            for n in names:
                z.write(os.path.join(top, n), n)
        print("%9d %s" % (os.path.getsize(arc), arc))
    return 0


if __name__ == "__main__":
    sys.exit(main())
