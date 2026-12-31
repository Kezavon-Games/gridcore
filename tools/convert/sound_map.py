#!/usr/bin/env python3
"""M4 step 1: the map from the scripts' sound names to the sounds of the banks.

Reads the FMOD Studio banks of the user's install (config/local.toml
game_path, folder resources/):
  - Master Bank.strings.bank: the string table (chunk STDT): GUID -> path
    ("event:/...", "bus:/..." ...);
  - each sound bank (sfx.bank, ...): the events and, through the GUIDs in
    their metadata chunks (timeline, instruments), the waveform resources
    ("WAV " chunks: the FSB5 subsound index).
Writes <work_path>/audio/sound_map.txt: one line per event, its path and the
bank's subsound numbers (1-based, as tools/convert/audio.py convert). The
file is the user's data (names from their install): it stays outside the
repository. This tool prints counts only, no names.

Format notes: the bank layout as read by the open-source FModBankParser
(github.com/Masusder/FModBankParser, Apache-2.0); this is our own reader.

Usage:
    python3 tools/convert/sound_map.py            # write the map, print counts
    python3 tools/convert/sound_map.py --pack OUT # and the device's sound pack
    python3 tools/convert/sound_map.py --music-dir OUT # and the device's music folder (pack/music)

The sound pack (pack/sfx.pak, little-endian; the user's data, made on their
PC like the art packs):
    "GCSF", u32 version 2, u32 sounds, u32 events,
    u32 event table offset, u32 list offset, u32 names offset,
    u32 the music's level (of music.bank's track --music)
    sounds x (u32 offset, u32 size): an OGG Vorbis file each
    events x (u32 name offset, u32 list index, u16 count, u16 0), sorted by name
    (u16 sound number (0-based), u16 its level in this event) of the lists
    names: NUL-terminated, without "event:" (as the scripts write them)
Each event plays one of its sounds (a random pick when it has more). A level
is a factor x 4096 (4096: as recorded): the game's own mix, the decibels of
the instrument, its tracks and the event in the bank (bank_levels). Random and
automated volume changes are not read; sound_measured.txt adds the difference
to the game where one was measured.
"""
import argparse
import os
import re
import struct
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
NONE24 = 0xFFFFFF
# list types of shared objects (mixer buses, bus effects, VCAs, snapshots)
SHARED_MAX = 100
SHARED = {b"IBUS", b"GBUS", b"MBUS", b"RBUS", b"BEFF", b"PEFF", b"SEFF", b"VCA ", b"SNAP"}


def config():
    out = {}
    try:
        for line in open(os.environ.get("GRIDCORE_CONFIG") or os.path.join(REPO, "config", "local.toml"), encoding="utf-8"):
            m = re.match(r'\s*(\w+)\s*=\s*"(.*)"', line)
            if m:
                out[m.group(1)] = m.group(2)
    except OSError:
        pass
    return out


def chunks(b, off, end, path=(), parent=-1):
    """(path of list types, id, body offset, body size, parent list offset) of every leaf chunk."""
    while off + 8 <= end:
        cid = b[off:off + 4]
        size = struct.unpack_from("<I", b, off + 4)[0]
        if cid in (b"RIFF", b"LIST"):
            yield from chunks(b, off + 12, off + 8 + size, path + (b[off + 8:off + 12],), off)
        else:
            yield path, cid, off + 8, size, parent
        off += 8 + size + (size & 1)


class Reader:
    def __init__(self, b, off):
        self.b, self.o = b, off

    def u8(self):
        v = self.b[self.o]
        self.o += 1
        return v

    def u16(self):
        v = struct.unpack_from("<H", self.b, self.o)[0]
        self.o += 2
        return v

    def u32(self):
        v = struct.unpack_from("<I", self.b, self.o)[0]
        self.o += 4
        return v

    def u24(self):
        v = self.b[self.o] | self.b[self.o + 1] << 8 | self.b[self.o + 2] << 16
        self.o += 3
        return v

    def x16(self):
        """a count: int16; bit 15 set: low 15 bits plus the next uint16 << 15"""
        v = self.u16()
        if v & 0x8000:
            v = (v & 0x7FFF) | (self.u16() << 15)
        return v

    def elem_list(self):
        """(count, element size) of a list header"""
        n = self.x16() >> 1
        return n, self.u16()

    def take(self, n):
        v = self.b[self.o:self.o + n]
        self.o += n
        return v


def string_table(b):
    """{guid bytes (16): path} from the STDT chunk of a strings bank"""
    for _, cid, off, size, _ in chunks(b, 0, len(b)):
        if cid != b"STDT":
            continue
        r = Reader(b, off)
        kind = r.u32()
        if kind != 1:
            raise SystemExit("string table type %d: only the 24-bit radix tree is read" % kind)
        n, es = r.elem_list()
        keys = []
        for _ in range(n):
            e = r.take(es)
            keys.append(struct.unpack_from("<I", e, 0)[0] & NONE24)
        ng, gs = r.elem_list()
        guids = [r.take(gs)[:16] for _ in range(ng)]
        blob_n = r.x16()
        blob = r.take(blob_n)
        nl = r.x16()
        leaves = [r.u24() for _ in range(nl)]
        np_ = r.x16()
        parents = [r.u24() for _ in range(np_)]
        out = {}
        for i, g in enumerate(guids):
            node, parts, guard = leaves[i] if i < len(leaves) else NONE24, [], 0
            while node != NONE24 and node < len(keys) and guard < 100000:
                k = keys[node]
                if k != NONE24 and k < len(blob):
                    parts.append(blob[k:blob.index(b"\0", k)].decode("utf-8", "replace"))
                node = parents[node] if node < len(parents) else NONE24
                guard += 1
            out[g] = "".join(reversed(parts))
        return out
    raise SystemExit("no STDT chunk in the strings bank")


def bank_events(b):
    """{event guid: sorted subsound indices (0-based)} of one sound bank.

    Every metadata chunk body starts with its own GUID (16 bytes). From an
    event (EVTB) the GUIDs inside each body are followed (timeline,
    instruments, containers) until waveform resources (WAV: GUID, uint16
    size, int32 sound bank, int32 subsound)."""
    # one node per list (an object's chunks are siblings: WAIT = WAIB + INST,
    # EVNT = EVTB + ...): its chunks' bodies joined, found by the leading 16
    # bytes of each of its chunks
    groups, alias, events, waves, node_type = {}, {}, [], {}, {}
    for path, cid, off, size, parent in chunks(b, 0, len(b)):
        if size < 16 or cid in (b"SND ", b"SNDH", b"STBL", b"HASH", b"STDT"):
            continue
        # the mixer (buses, effects, VCAs, snapshots) is shared by many
        # events: not a way to an event's sounds
        if path and path[-1] in SHARED:
            continue
        g = bytes(b[off:off + 16])
        # an object's list (WAIT, MUIT, EVNT ...) joins its chunks; a
        # collection's list (WAVS, CTRS ...: type ending in S) does not
        node = parent if path and not path[-1].endswith(b"S") else off
        node_type[node] = path[-1] if path else b""
        groups.setdefault(node, []).append(bytes(b[off:off + size]))
        alias.setdefault(g, node)
        if cid == b"EVTB":
            events.append(g)
        elif cid == b"WAV " and size >= 26:
            waves[g] = struct.unpack_from("<i", b, off + 22)[0]
    bodies = {g: b"".join(groups[p]) for g, p in alias.items()}
    known = set(bodies)
    event_set = set(events)

    def walk(ev, banned):
        seen, todo, subs = {ev}, [ev], set()
        while todo:
            g = todo.pop()
            if g in waves:
                subs.add(waves[g])
                continue
            body = bodies[g]
            for k in range(16, len(body) - 15):
                h = body[k:k + 16]
                # another event only through an event instrument (EVIT: an
                # instrument that plays an event)
                if h in event_set and node_type.get(alias[g]) != b"EVIT":
                    continue
                if h in known and h not in seen and alias[h] not in banned:
                    seen.add(h)
                    todo.append(h)
        return subs, {alias[h] for h in seen if h != ev}

    # an object that most events pass through (a shared parameter, a master
    # track's link: 3 waveforms were reached by all 663 events) is not a way to
    # an event's own sounds: objects reached by more than SHARED_MAX events
    # are left out (two passes)
    reach = {}
    for ev in events:
        for grp in walk(ev, set())[1]:
            reach[grp] = reach.get(grp, 0) + 1
    banned = {grp for grp, n in reach.items() if n > SHARED_MAX}
    out = {}
    for ev in events:
        out[ev] = sorted(walk(ev, banned)[0])
    return out


NO_GUID = bytes(16)


def guid_list(b, o):
    """([guids], offset after it) of an element list whose elements start with a GUID"""
    n = struct.unpack_from("<H", b, o)[0] >> 1
    o += 2
    if not n:
        return [], o
    size = struct.unpack_from("<H", b, o)[0]
    o += 2
    return [bytes(b[o + i * size:o + i * size + 16]) for i in range(n)], o + n * size


def bank_levels(banks):
    """{event guid: {(bank number, subsound 0-based): decibels}} over the banks' bytes.

    The volume (float, dB) is in each instrument (INST, offset 16) and in each
    bus (BUS, after the two effect lists); an instrument's output (INST,
    offset 83) and a bus's output (offset 18) name the next bus, up to the
    event's master track; the event's input bus goes on to the game's mixer.
    A playlist's (MUIT) sounds add their own volume to the playlist's, an event
    instrument (EVIT) adds the played event's. The loudest place counts when a
    sound is in an event more than once."""
    buses, insts, events, holders, waves = {}, {}, {}, {}, {}
    for bi, b in enumerate(banks):
        groups = {}
        for _, cid, off, size, parent in chunks(b, 0, len(b)):
            if cid in (b"SND ", b"SNDH", b"STBL", b"HASH", b"STDT"):
                continue
            body = bytes(b[off:off + size])
            groups.setdefault(parent, {}).setdefault(cid, body)
            if cid == b"WAV " and size >= 26:
                waves[body[:16]] = (bi, struct.unpack_from("<i", body, 22)[0])
            elif cid == b"EVTB" and size >= 80:
                events[body[:16]] = body
            elif cid in (b"TLNB", b"PMLB"):
                holders[body[:16]] = body
        for g in groups.values():
            for head in (b"IBSB", b"GBSB", b"MBSB", b"RBSB"):
                if head in g and b"BUS " in g:
                    o = guid_list(g[b"BUS "], guid_list(g[b"BUS "], 5)[1])[1]
                    buses[g[head][:16]] = (g[head][18:34], struct.unpack_from("<f", g[b"BUS "], o + 2)[0])
            for head in (b"WAIB", b"MUIB", b"EVIB"):
                if head in g and len(g.get(b"INST", b"")) >= 99:
                    i = g[b"INST"]
                    insts[g[head][:16]] = (head, g[head][16:32], struct.unpack_from("<f", i, 16)[0], i[83:99],
                                           g.get(b"PLST", b""))

    def named(body, known, k):
        out = []
        while k + 16 <= len(body):
            if body[k:k + 16] in known:
                out.append(body[k:k + 16])
                k += 16
            else:
                k += 1
        return out

    def route(g):
        db = 0.0
        for _ in range(32):
            if g not in buses:
                break
            db += buses[g][1]
            g = buses[g][0]
        return db

    def inst_levels(g, depth):
        head, target, vol, out, playlist = insts[g]
        base = vol + route(out)
        if head == b"WAIB":
            return [(waves[target], base)] if target in waves else []
        if head == b"EVIB":
            sub = inside(target, depth + 1) if target in events and depth < 4 else []
        else:
            sub = [x for h in named(playlist, insts, 0) if depth < 8 for x in inst_levels(h, depth + 1)]
        return [(w, base + db) for w, db in sub]

    def inside(ev, depth):
        body = events[ev]
        out = []
        for h in [body[32:48]] + named(body, holders, 80):
            for i in named(holders.get(h, b""), insts, 16):
                out += inst_levels(i, depth)
        return out

    res = {}
    for ev, body in events.items():
        mixer = route(body[48:64])
        lv = {}
        for w, db in inside(ev, 0):
            lv[w] = max(lv.get(w, -200.0), db + mixer)
        res[ev] = lv
    return res


def measured(path):
    """{event name: decibels} of tools/convert/sound_measured.txt: what the
    game plays louder (or softer) than the bank's volumes say (the effects and
    the game's mixer are not read). Measured in the VM, tools/vm/sndrec.ps1"""
    out = {}
    if os.path.isfile(path):
        for line in open(path, encoding="utf-8"):
            f = line.split("#")[0].split()
            if len(f) == 2:
                out[f[0]] = float(f[1])
    return out


def level(db):
    """decibels as the pack's factor x 4096"""
    return max(0, min(65535, int(round(4096 * 10 ** (db / 20.0)))))


MUSIC_INDEX = "index.txt"


def music_tracks(b, param=0.0):
    """{event guid: track} of a music bank: how its timeline plays.

    A timeline (TLNB: GUID, legacy GUID, two lists of trigger boxes (instrument
    GUID, start, length; 1/48000 s), a uint32 list, named markers) holds the
    instruments; a loop region is a transition (TRNB: GUID, destination GUID,
    start, end) to itself: from its end back to the marker with its GUID. A
    track: sub (the longest sound heard, 0-based), intro (the sound that ends
    where it starts, or None), delay, loop (seconds of the sound after which it
    starts again while its rest rings out; None: at its end) and once (nothing
    repeats it). Volumes that a parameter moves (CTRL + CURV of a bus) are taken
    at param; the levels are bank_levels' without them."""
    tick = 48000.0
    waves, insts, bodies, loops, curve, moved, owner, groups = {}, {}, {}, {}, {}, {}, {}, {}
    for _, cid, off, size, parent in chunks(b, 0, len(b)):
        if cid in (b"SND ", b"SNDH", b"STBL", b"HASH", b"STDT"):
            continue
        d = bytes(b[off:off + size])
        groups.setdefault(parent, {}).setdefault(cid, d)
        if cid == b"WAV " and size >= 26:
            waves[d[:16]] = struct.unpack_from("<i", d, 22)[0]
        elif cid == b"TLNB":
            bodies[d[:16]] = d
        elif cid == b"TRNB" and d[:16] == d[16:32]:
            loops[d[:16]] = struct.unpack_from("<I", d, 36)[0] / tick
        elif cid == b"CURV":
            n, size1 = struct.unpack_from("<HH", d, 32)
            curve[d[:16]] = [struct.unpack_from("<ff", d, 36 + i * size1) for i in range(n >> 1)]
        elif cid == b"CTRL" and struct.unpack_from("<i", d, 48)[0] == 0:
            moved[d[16:32]] = d[32:48]
        elif cid == b"EVTB" and size >= 80:
            owner[d[:16]] = d[32:48]
    for g in groups.values():
        for head in (b"WAIB", b"MUIB"):
            if head in g and len(g.get(b"INST", b"")) >= 99:
                insts[g[head][:16]] = (head, g[head][16:32], g[b"INST"][83:99], struct.unpack_from("<i", g[b"INST"], 24)[0],
                                       g.get(b"PLST", b""))

    def boxes(d, o):
        n = struct.unpack_from("<H", d, o)[0] >> 1
        o += 2
        if not n:
            return [], o
        size = struct.unpack_from("<H", d, o)[0]
        o += 2
        return [d[o + i * size:o + (i + 1) * size] for i in range(n)], o + n * size

    def at(c):
        pts = curve.get(c, [])
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            if x0 <= param <= x1 and x1 > x0:
                return y0 + (y1 - y0) * (param - x0) / (x1 - x0)
        return pts[-1][1] if pts else 0.0

    out = {}
    for ev, tl in owner.items():
        d = bodies.get(tl)
        if not d:
            continue
        a, o = boxes(d, 32)
        c, o = boxes(d, o)
        _, o = boxes(d, o)
        marks, o = boxes(d, o)
        parts = []
        for x in a + c:
            g = x[:16]
            start, length = (v / tick for v in struct.unpack_from("<II", x, 16))
            if g not in insts:
                continue
            head, target, route, count, playlist = insts[g]
            if head == b"MUIB":  # a playlist: its first sound
                for k in range(len(playlist) - 15):
                    if playlist[k:k + 16] in insts:
                        target = insts[playlist[k:k + 16]][1]
                        break
            if target not in waves or (route in moved and at(moved[route]) < -30.0):
                continue
            parts.append((length, -start, waves[target], count))
        if not parts:
            continue
        length, start, sub, count = max(parts)
        start = -start
        intro = [p for p in parts if abs(-p[1] + p[0] - start) < 0.02]
        t = {"sub": sub, "intro": intro[0][2] if intro else None,
             "delay": -intro[0][1] if intro else start, "loop": None, "once": count == 0}
        for x in marks:
            if x[:16] in loops:
                begin = struct.unpack_from("<I", x, 16)[0] / tick
                end = loops[x[:16]]
                if abs(begin - start) < 0.05 and end > start:
                    t["loop"] = end - start
                    t["once"] = False
        out[ev] = t
    return out


def write_music(out, tracks, names, levels, bi, audio_dir):
    """the device's music folder: the tracks' OGG files (tools/convert/audio.py
    all) and index.txt, a line each: event, file, intro file or -, level x 4096,
    loop (ms after which the file starts again, 0: at its end), delay ms, once.
    tracks: [(suffix of the event's name, music_tracks result)]"""
    os.makedirs(out, exist_ok=True)
    lines, files = [], set()
    for suffix, tr in tracks:
        for g, t in tr.items():
            if g not in names or not names[g].startswith("event:"):
                continue
            db = levels.get(g, {}).get((bi, t["sub"]))
            if db is None:
                continue
            fs = [t["sub"]] + ([t["intro"]] if t["intro"] is not None else [])
            if not all(os.path.isfile(os.path.join(audio_dir, "%03d.ogg" % (s + 1))) for s in fs):
                continue
            files.update(fs)
            lines.append("%s%s %03d.ogg %s %d %d %d %d" % (
                names[g][len("event:"):], suffix, t["sub"] + 1,
                "-" if t["intro"] is None else "%03d.ogg" % (t["intro"] + 1), level(db),
                round(1000 * (t["loop"] or 0)), round(1000 * t["delay"]), t["once"]))
    size = 0
    for s in sorted(files):
        n = "%03d.ogg" % (s + 1)
        data = open(os.path.join(audio_dir, n), "rb").read()
        size += len(data)
        with open(os.path.join(out, n), "wb") as f:
            f.write(data)
    with open(os.path.join(out, MUSIC_INDEX), "w", encoding="utf-8") as f:
        f.write("\n".join(sorted(lines)) + "\n")
    return len(lines), len(files), size


SOUND_BANKS = ("sfx.bank", "ambience.bank")  # music streams on its own (gp_music)


def write_pack(out, rows, audio_dir, music=4096):
    """rows: (name, bank, [(1-based subsound, level)]); the OGG files are
    audio_dir/<bank without .bank>/NNN.ogg (tools/convert/audio.py all)"""
    sounds, index, events = [], {}, []
    for name, bank, subs in rows:
        lst = []
        for n, lv in subs:
            key = (bank, n)
            if key not in index:
                path = os.path.join(audio_dir, bank[:-5], "%03d.ogg" % n)
                if not os.path.isfile(path):
                    continue
                index[key] = len(sounds)
                sounds.append(open(path, "rb").read())
            lst.append((index[key], lv))
        if lst:
            events.append((name[len("event:"):] if name.startswith("event:") else name, lst))
    events.sort(key=lambda e: e[0].encode())
    head = 4 + 4 * 7
    table = head + 8 * len(sounds)
    data_off = table
    offs = []
    for snd in sounds:
        offs.append((data_off, len(snd)))
        data_off += len(snd)
    ev_off = data_off
    list_off = ev_off + 12 * len(events)
    names, lists, ev_rows = b"", [], []
    for name, lst in events:
        ev_rows.append(struct.pack("<IIHH", len(names), len(lists), len(lst), 0))
        names += name.encode() + b"\0"
        lists += lst
    names_off = list_off + 4 * len(lists)
    with open(out, "wb") as f:
        f.write(b"GCSF" + struct.pack("<7I", 2, len(sounds), len(events), ev_off, list_off, names_off, music))
        for o, n in offs:
            f.write(struct.pack("<II", o, n))
        for snd in sounds:
            f.write(snd)
        f.write(b"".join(ev_rows))
        for s, lv in lists:
            f.write(struct.pack("<HH", s, lv))
        f.write(names)
    return len(sounds), len(events), os.path.getsize(out)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack", help="also write the device's sound pack here")
    ap.add_argument("--music", type=int, default=1, help="the music.bank track (1-based) that is pack/music.ogg")
    ap.add_argument("--music-dir", help="also write the device's music folder here (pack/music)")
    a = ap.parse_args(argv)
    cfg = config()
    game, work = cfg.get("game_path"), cfg.get("work_path")
    if not game or not work:
        raise SystemExit("config/local.toml needs game_path and work_path")
    res = os.path.join(game, "resources")
    names = string_table(open(os.path.join(res, "Master Bank.strings.bank"), "rb").read())
    paths = list(names.values())
    print("string table: %d paths (%d events)" % (len(paths), sum(p.startswith("event:/") for p in paths)))
    lines, stats, rows = [], [], []
    banks = [b for b in ("sfx.bank", "ambience.bank", "music.bank", "Master Bank.bank")
             if os.path.isfile(os.path.join(res, b))]
    data = [open(os.path.join(res, b), "rb").read() for b in banks]
    levels = bank_levels(data)
    unknown, dbs = 0, []
    extra = measured(os.path.join(os.path.dirname(os.path.abspath(__file__)), "sound_measured.txt"))
    for bi, bank in enumerate(banks):
        evs = bank_events(data[bi])
        named = [g for g in evs if g in names]
        with_sound = [g for g in named if evs[g]]
        stats.append("%s: %d events, %d named, %d with sounds" % (bank, len(evs), len(named), len(with_sound)))
        for g in sorted(named, key=lambda g: names[g]):
            lines.append("%s %s %s" % (names[g], bank, " ".join(str(s + 1) for s in evs[g])))
            if bank in SOUND_BANKS:
                known = levels.get(g, {})
                lst = []
                for s in evs[g]:
                    db = known.get((bi, s))
                    if db is None:  # no way found: as the event's loudest sound, else a usual level
                        unknown += 1
                        db = max(known.values(), default=-10.0)
                    db += extra.get(names[g].replace("event:", "", 1), extra.get("*", 0.0))
                    dbs.append(db)
                    lst.append((s + 1, level(db)))
                rows.append((names[g], bank, lst))
    for s in stats:
        print(s)
    out = os.path.join(work, "audio", "sound_map.txt")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        f.write("# event path, bank, subsound numbers (1-based; tools/convert/audio.py convert BANK N)\n")
        f.write("\n".join(lines) + "\n")
    print("written: %d events (outside the repository)" % len(lines))
    if a.pack:
        dbs.sort()
        print("levels: %d sounds in events, %.1f to %.1f dB, median %.1f; %d not found"
              % (len(dbs), dbs[0], dbs[-1], dbs[len(dbs) // 2], unknown))
        track = [v[(bi, a.music - 1)] for v in levels.values() for bi, b in enumerate(banks)
                 if b == "music.bank" and (bi, a.music - 1) in v]
        music = max(track, default=-13.0)
        print("music track %d: %.1f dB%s" % (a.music, music, "" if track else " (not found: the usual level)"))
        ns, ne, size = write_pack(a.pack, rows, os.path.join(work, "audio"), level(music))
        print("sound pack: %d sounds, %d events, %.1f MB" % (ns, ne, size / 1e6))
    if a.music_dir and "music.bank" in banks:
        bi = banks.index("music.bank")
        still, menu = music_tracks(data[bi], 0.0), music_tracks(data[bi], 1.0)
        # the main menu's other layer (its parameter at 1); the same events else
        other = {g: t for g, t in menu.items() if t != still.get(g)}
        n, nf, size = write_music(a.music_dir, [("", still), ("@1", other)], names, levels, bi,
                                  os.path.join(work, "audio", "music"))
        print("music folder: %d tracks (%d with a second layer), %d files, %.1f MB" % (n, len(other), nf, size / 1e6))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
