#!/usr/bin/env python3
"""G7: measure which image the game draws for each terrain, from game pictures.

Pairs: each watcher line "request 'end turn N frame F' ... picture
trn_K.png" (watcher of 2026-11-03: one picture just before End Turn) gives
the last recorder state of team 1 with frame <= F and that picture. The
board is static then (the mechs have acted). For each tile of the state the tool tests every image of the
mission's tile set at the tile position (anchor + Location offset, or the
floor default (-28, 1)) and adds the share of equal RGB565 pixels of the
image's top part (rows above the tile's lower half; the tile in front covers
the side faces). The tile set is the one whose ground_0 matches best on the
ground tiles. Pictures and art stay outside the repository; numbers only.

Usage:
    art_terrain.py WATCHER_LOG SNAP_DIR LOCATIONS LOG.jsonl [LOG.jsonl ...]
"""
import argparse
import collections
import glob
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import art_measure as am  # noqa: E402
import pack  # noqa: E402
import pngread  # noqa: E402

IMG = os.path.join(pack.read_config_value("work_path") or "", "extracted", "resource", "img")
ORIGIN = (320, 17)  # tile anchor of (0, 0) in picture snap_63405 (measured); other pictures differ:
                    # the origin is searched per picture (find_origin)
FLOOR_DEFAULT = (-28, 1)
TILE_SETS = ("grass", "sand", "snow", "acid", "volcano", "lava")
TOP_ROWS = 22  # image rows tested: the top face of a floor tile


def anchor(x, y, origin=ORIGIN):
    return origin[0] + 28 * (x - y), origin[1] + 21 * (x + y)


def find_origin(pic, ground, pts_by_set):
    """(share, tile set, origin) with the best mean ground_0 share over the ground tiles."""
    best = (0.0, None, None)
    for ts, pts in pts_by_set.items():
        sample = pts[::4]
        for oy in range(0, 90):
            for ox in range(300, 341):
                v = 0.0
                for x, y in ground[:12]:
                    ax, ay = anchor(x, y, (ox, oy))
                    v += share_at(pic, sample, ax - 28, ay + 1)
                v /= max(1, min(12, len(ground)))
                if v > best[0]:
                    best = (v, ts, (ox, oy))
    return best


def log_requests(log):
    """{(frame, turn)} of the log's end_turn request events. Frame numbers
    start again in each log, so a watcher line belongs to this log only when
    its (frame, turn) is here."""
    out = set()
    with open(log, "rb") as f:
        for line in f:
            if b'"ev":"end_turn"' in line and b'"step":"request"' in line:
                d = json.loads(line)
                out.add((d.get("frame"), d.get("turn")))
    return out


def requests(watcher_log, snap_dir, keys=None):
    """[(frame, picture path)] of end turn requests whose picture is kept
    (only those with (frame, turn) in keys, when given)."""
    out = []
    # names: trn_NNNN.png (until 2026-11-04; reused after watcher restarts) or
    # trn/trn_YYYYMMDD_HHMMSS_mmm.png (unique)
    pat = re.compile(r"request 'end turn (\d+) frame (\d+) try \d+': pressed .*picture (trn[\w/]*\.png)")
    with open(watcher_log, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = pat.search(line)
            if not m or not os.path.isfile(os.path.join(snap_dir, m.group(3))):
                continue
            if keys is not None and (int(m.group(2)), int(m.group(1))) not in keys:
                continue
            out.append((int(m.group(2)), os.path.join(snap_dir, m.group(3))))
    return out


def states_before(log, frames):
    """{frame: last team-1 state with frame <= frame} for the requested frames."""
    want = sorted(frames)
    out, last, i = {}, None, 0
    with open(log, "rb") as f:
        for line in f:
            if b'"ev":"state"' not in line:
                continue
            s = json.loads(line)
            fr = s.get("frame") or 0
            while i < len(want) and fr > want[i]:
                if last is not None:
                    out[want[i]] = last
                i += 1
            if s.get("team") == 1:
                last = s
    while i < len(want) and last is not None:
        out[want[i]] = last
        i += 1
    return out


_tpl = {}


def top_template(path):
    if path not in _tpl:
        w, h, pts = am.template(path)
        _tpl[path] = [(x, y, v) for x, y, v in pts if y < TOP_ROWS]
    return _tpl[path]


def share_at(pic, pts, x0, y0):
    W, H, px = pic
    ok = n = 0
    for dx, dy, v in pts:
        X, Y = x0 + dx, y0 + dy
        if 0 <= X < W and 0 <= Y < H:
            n += 1
            ok += px[Y * W + X] == v
    return ok / n if n else 0.0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("watcher_log")
    ap.add_argument("snap_dir")
    ap.add_argument("locations")
    ap.add_argument("logs", nargs="+")
    ap.add_argument("--only", help="test only these cases: 'SET:TERRAIN:FLAGS,...' (flags = tile flags & 15)")
    ap.add_argument("--extra", action="store_true",
                    help="also test the grass tile set's images and the images directly in combat/")
    ap.add_argument("--files", help="also test these images: glob patterns below img/, comma separated "
                    "(example: effects/acid_pool*.png); an image with a Location offset is drawn at anchor + offset")
    a = ap.parse_args(argv)
    with open(a.locations, encoding="utf-8") as f:
        locs = pack.parse_locations(f)
    only = None
    if a.only:
        only = set()
        for item in a.only.split(","):
            t, ter, fl = item.split(":")
            only.add((t, int(ter), int(fl)))
    # per (tile set, terrain, tile flags & 0x0F, health): image -> [sum share, count]
    score = collections.defaultdict(lambda: collections.defaultdict(lambda: [0.0, 0]))
    pairs = 0
    origins = collections.Counter()
    for log in a.logs:
        reqs = requests(a.watcher_log, a.snap_dir, log_requests(log))
        st = states_before(log, [fr for fr, _ in reqs])
        for fr, picture in reqs:
            s = st.get(fr)
            if s is None or s.get("frame", 0) < fr - 4000:
                continue
            w, h, rgba = pngread.read(picture)
            pic = am.shrink(w, h, rgba, 2, 0, 0)
            W, H = s["size"]
            occupied = {(p[2], p[3]) for p in s["pawns"] if p[4] > 0}
            ground = [(i % W, i // W) for i, tl in enumerate(s["tiles"]) if tl[0] == 0 and not tl[2] and (i % W, i // W) not in occupied]
            if len(ground) < 4:
                continue
            sets = {t: top_template(os.path.join(IMG, "combat", "tiles_" + t, "ground_0.png")) for t in TILE_SETS}
            share, ts, origin = find_origin(pic, ground, sets)
            if share < 0.6:
                continue  # not this log's mission, or the board moved
            pairs += 1
            origins[origin] += 1
            files = sorted(glob.glob(os.path.join(IMG, "combat", "tiles_" + ts, "*.png")))
            if a.extra:
                files += sorted(glob.glob(os.path.join(IMG, "combat", "tiles_grass", "*.png"))) if ts != "grass" else []
                files += sorted(glob.glob(os.path.join(IMG, "combat", "*.png")))
            for pat in (a.files.split(",") if a.files else []):
                files += sorted(glob.glob(os.path.join(IMG, pat)))
            for i, tl in enumerate(s["tiles"]):
                x, y = i % W, i // W
                if (x, y) in occupied:
                    continue
                key = (ts, tl[0], tl[2] & 0x0F, tl[1])
                if only is not None and (ts, tl[0], tl[2] & 0x0F) not in only:
                    continue
                ax, ay = anchor(x, y, origin)
                for fpath in files:
                    name = os.path.relpath(fpath, IMG).replace(os.sep, "/")
                    dx, dy = locs.get(name, FLOOR_DEFAULT)
                    sc = share_at(pic, top_template(fpath), ax + dx, ay + dy)
                    e = score[key][os.path.relpath(fpath, IMG)]
                    e[0] += sc
                    e[1] += 1
    print("pairs used:", pairs, "origins:", dict(origins))
    for key in sorted(score):
        ranked = sorted(score[key].items(), key=lambda kv: -kv[1][0] / kv[1][1])
        n = ranked[0][1][1]
        top = ", ".join("%s %.2f" % (k, v[0] / v[1]) for k, v in ranked[:3])
        print("tiles %s terrain %d flags %d health %d (%d tiles): %s" % (key + (n,) + (top,)))


if __name__ == "__main__":
    main(sys.argv[1:])
