#!/usr/bin/env python3
"""The picture pack made two ways: by the program that runs on the device (install/in_pack.c:
one pack, all tile sets) and by pack.py (one pack an island). For each island every picture
and every animation must be the same, to the byte. About 80 seconds.

  check_packs.py GAME_DIR WORK_DIR PACK_PROGRAM

WORK_DIR: the kept work folder of make_pack.py (--work DIR --keep): the art and the three
probe files. Run it after each change of pack.py or in_pack.c.
"""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SETS = ("grass", "sand", "snow", "acid", "volcano", "lava")
GRASS = "combat/tiles_grass/"


def load(path):
    """({name: (w, h, x, y, flags, pixels, mask)}, {name: (picture's name, the other fields)})"""
    with open(path, "rb") as f:
        d = f.read()
    _, _, ni, na, it, at, st, _ = struct.unpack_from("<4s7I", d, 0)
    names, images, anims = [], {}, {}
    for i in range(ni):
        n, w, h, x, y, fl, _, px, mk, _, _ = struct.unpack_from("<IHHhhHHIIII", d, it + 32 * i)
        names.append(d[st + n:d.index(b"\0", st + n)].decode())
        images[names[i]] = (w, h, x, y, fl, d[px:px + w * h * 2], d[mk:mk + ((w + 1) // 2 if fl & 2 else (w + 7) // 8) * h])
    for i in range(na):
        n, im, *rest = struct.unpack_from("<IIhhHHHhBBHII", d, at + 32 * i)
        anims[d[st + n:d.index(b"\0", st + n)].decode()] = (names[im], tuple(rest))
    return images, anims


def differences(tiles, ref, one):
    """What the island's own pack has and the pack of all has not, or other, with the set's
    pictures as gd_pack_set_tiles and the board (find_floor) choose them."""
    out = ["picture " + n for n, v in ref[0].items() if one[0].get(n) != v]
    for n, (image, rest) in ref[1].items():
        im, r = one[1].get(n, ("", ()))
        own = im.replace(GRASS, "combat/tiles_%s/" % tiles)
        if im and own in one[0]:
            im, w = own, one[0][own][0]
            r = r[:3] + (w // r[2] if r[2] > 1 and w >= r[2] else 0,) + r[4:]
        if (im, r) != (image, rest):
            out.append("animation " + n)
    return out


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    game, work, program = sys.argv[1:]
    probes = [os.path.join(work, "probe_%s.txt" % k) for k in ("locations", "anims", "pawns")]
    env = dict(os.environ, GRIDCORE_CONFIG=os.path.join(work, "local.toml"))
    jobs = [subprocess.Popen([sys.executable, os.path.join(HERE, "pack.py"), "build", "--tiles", t, "--board-scale", "8/7",
                              "--locations", probes[0], "--anims", probes[1], "--pawns", probes[2], "--work-path", work,
                              "--game-path", game, "--out-name", "check_%s.pak" % t], env=env, stdout=subprocess.DEVNULL) for t in SETS]
    with tempfile.TemporaryDirectory(dir=work) as out:
        subprocess.run([program, game, out, *probes], check=True)
        one = load(os.path.join(out, "islands.pak"))
    bad, used = 0, set()
    for t, j in zip(SETS, jobs):
        path = os.path.join(work, "pack", "check_%s.pak" % t)
        if j.wait() != 0:
            sys.exit("pack.py failed: " + t)
        ref = load(path)
        os.remove(path)
        d = differences(t, ref, one)
        used |= set(ref[0])
        print("%-8s %d pictures, %d animations: %s" % (t, len(ref[0]), len(ref[1]), "DIFFERENT: %s" % d[:5] if d else "the same"))
        bad += len(d)
    print("in no island's pack: %s" % (sorted(set(one[0]) - used)[:5] or "none"))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
