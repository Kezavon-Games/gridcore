#!/usr/bin/env python3
"""G7 step 1: write a device pack (format GCPK version 1) from the user's install.

Inputs (all outside the repository):
  - the extracted art: <work_path>/extracted/resource/img (tools/convert/resdat.py extract)
  - the image offsets: the output of `gridcore_script_probe GAME --api FILE --locations`
  - the animation table: the output of `gridcore_script_probe GAME --api FILE --anims`
  - the pawn types (optional): the output of `gridcore_script_probe GAME --api FILE --pawns`

Location entries without an image (building_N_k: the offset of piece k of a
building drawn with N pieces) become animation entries "loc:NAME" whose
position is the offset and whose image is the island's building sheet.

Pawn entries: for each pawn type the pack has an animation entry "pawn:TYPE"
(a copy of its idle animation: Image + "a" when that entry exists, else
Image) with the row set to the type's ImageOffset. Image rows: an image with
Height = N holds N colour variants stacked (measured 2026-11-03: Hornet
192 = 4 x 48, Scarab 117 = 3 x 39; Hornet1 row 0 matched a game picture).
Also "pawn_death:TYPE" (Image + "d": the death strips, e.g. scorpiond),
"pawn_broken:TYPE" (Image + "_broken": a destroyed mech), "pawn_wbroken:TYPE"
(Image + "w_broken": the wreck in water), "pawn_off:TYPE" (not powered) and
"pawn_water:TYPE" (Image + "w": the unit in water, e.g. MechPunchw) and
"pawn_emerge:TYPE" (Image + "e": a Vek coming out of the ground) when
those entries exist, with the same row. That the engine plays these entries is read from
their names only (PROVISIONAL: not compared with game pictures yet).

The probe runs the game's own scripts with our script layer, so no offset or
frame count is guessed or copied into the repository. The pack holds game art:
it is written to <work_path>/pack/ and must never be committed.

Pack format, all integers little-endian:
    header, 32 bytes:
        char[4] magic "GCPK"; u32 version (1); u32 image count; u32 anim count;
        u32 image table offset; u32 anim table offset;
        u32 string table offset; u32 string table size
    image table, 32 bytes per image, sorted by name (byte order):
        u32 name (offset in the string table)
        u16 width, u16 height
        i16 location x, i16 location y (the game's Location offset)
        u16 flags (bit 0: the image has a Location entry; bit 1: the mask is
                   4-bit alpha)
        u16 reserved (0)
        u32 pixel offset (RGB565, width * height * 2 bytes, rows top to bottom)
        u32 mask offset (1 bit per pixel, rows padded to whole bytes, bit 7 = left;
                         with flag bit 1: 4 bits of alpha per pixel (alpha >> 4),
                         rows padded to whole bytes, the high nibble = left)
        u32 reserved (0), u32 reserved (0)
    anim table, 32 bytes per animation, sorted by name (byte order):
        u32 name (offset in the string table)
        u32 image index (in the image table)
        i16 pos x * 2, i16 pos y * 2 (half pixels: the scripts use .5 values)
        u16 frames (NumFrames; 0 = not set)
        u16 frame width (image width / frames when it divides; else 0)
        u16 time in ms per frame (0xFFFF = not set)
        i16 height (-1 = not set)
        u8 loop (0, 1; 0xFF = not set)
        u8 row (the colour-variant row; set on "pawn:TYPE" entries, else 0)
        u16 reserved, u32 reserved, u32 reserved
    string table: names, each ended by a NUL byte
    pixel and mask data; every block starts at a 4-byte boundary

Alpha becomes a 1-bit mask (opaque when alpha >= 128), as in the device spike.
An image whose visible pixels are more than 10 % partly transparent (alpha 16
to 239) gets a 4-bit alpha mask instead:
the game blends such images over the floor (measured 2026-11-03 on the acid
pools, docs/research/g7-plan.md).
No conversion happens on the device.

Image set (one pack per island, design notes section 9): combat/ without the
other islands' tile folders, units/, effects/. The Advanced Edition's art
(advanced/): its player mechs, mission units, snow bots, combat images,
effects and weapon icons (2026-11-28: its squads are playable; their mechs
were invisible), about 2.6 MB raw; its Vek (advanced/units/aliens, 4 MB)
since 2026-12-23 (the Advanced Content switches of a new campaign).

Usage:
    python3 tools/convert/pack.py build --tiles grass --locations LOC.txt --anims ANIMS.txt [--pawns PAWNS.txt]
    python3 tools/convert/pack.py synthetic OUT.pak    (test pack, no game data)
"""

import argparse
import math
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pngread  # noqa: E402
import ttf  # noqa: E402

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CONFIG_PATH = os.environ.get("GRIDCORE_CONFIG") or os.path.join(REPO_ROOT, "config", "local.toml")  # another one: make_pack.py
IMG_RELPATH = os.path.join("extracted", "resource", "img")
MAGIC = b"GCPK"
VERSION = 1
HEADER = struct.Struct("<4s7I")
IMAGE = struct.Struct("<IHHhhHHIIII")
ANIM = struct.Struct("<IIhhHHHhBBHII")
FLAG_LOCATION = 1
FLAG_ALPHA4 = 2
TILE_SETS = ("grass", "sand", "snow", "acid", "volcano", "lava")
FOLDERS = ("combat/", "units/", "effects/", "weapons/", "advanced/units/player/", "advanced/units/mission/",
           "advanced/units/snowbots/", "advanced/units/aliens/", "advanced/combat/", "advanced/effects/", "advanced/weapons/")
# interface images (img/ui/): drawn for the game's 1280 x 720 window, so the
# pack holds them at half size (every second pixel, the odd ones: the phase
# of the game pictures at the 1:1 scale, as the fonts). docs/research/hud.md.
UI_IMAGES = ("main_menus/lock.png",  # a locked pilot (the hangar's pilot choice)
             "portraits/level_pip1.png", "portraits/level_pip2.png", "portraits/level_pip3.png",  # the pilot's rank (battle mech rows)
             "ui/options.png", "ui/power.png", "ui/power_off.png", "ui/star.png", "ui/star_off.png",
             "ui/core.png", "ui/core_off.png", "ui/combat/attackorder_on.png", "ui/icon_repair.png")
# bitmap fonts for the interface.
# key, the install's font file, the pixel size at the 1:1 art scale, the
# sampling phase, the change to each advance. Measured 2026-11-11 on a 640 x 360 game picture: the top
# bar's labels (POWER, UNDO: 135 of 144 pixels) are JustinFont11Bold at 8,
# "End Turn" is Justin15 at 15 with 1 px less per advance (72 px wide in the
# picture; the game draws them at twice the size in its 1280 x 720 window).
# docs/research/hud.md.
# A sixth field: samples per pixel side (smooth fonts: anti-aliased, 4-bit
# alpha, as the game's halved text has grey edge pixels).
# The interface is drawn 1.5 times the game's 1:1 layout (tester 2026-11-11:
# "interface 1.5x, keep board 1x"): the sizes below are the measured ones
# times 1.5 (label 8 -> 12, button 15 -> 22, small 7.5 -> 11), smooth.
HUD_SCALE = 1.5
POD_SCALE = 1.2  # the menus' scale of the game's 1:1 layout (our Region Secured panel 300 wide, the game's 250)


def weapon_icon_files(img, wd):
    """The .png files under img/wd, subfolders included (weapons/passives/), as paths relative to wd."""
    d = os.path.join(img, wd)
    out = []
    if os.path.isdir(d):
        for root, _, files in os.walk(d):
            for f in files:
                if f.endswith(".png"):
                    out.append(os.path.relpath(os.path.join(root, f), d).replace(os.sep, "/"))
    return sorted(out)


# The squads' colours. The install has every mech in the first squad's colours;
# the game recolours it by the pawn type's ImageOffset: a table of eight colours
# a squad in scripts/color_map.lua (tools/vm/palettes.py measured the same ones
# in the game's pictures).
PALETTE = {}  # "units/player/mech_laser" -> {rgb bytes: rgb bytes}
SQUAD_COLORS = {}  # ImageOffset -> [rgb bytes] in PALETTE_KEYS' order: the pack's palette/mechs (data/gd_colors.h)
PALETTE_KEYS = ("887e44", "3f4b32", "434844", "0f1610", "222422", "1d281f", "869278", "dd8d8c")


def squad_colors(text):
    """scripts/color_map.lua -> [[rgb bytes, ...] of each ImageOffset]"""
    text = re.sub(r"--[^\n]*", "", re.sub(r"--\[\[.*?\]\]", "", text, flags=re.S))
    out = []
    for block in re.findall(r"\{([^{}]*)\}", text):
        c = [bytes(int(v) for v in m) for m in re.findall(r"GL_Color\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)", block)]
        if len(c) >= len(PALETTE_KEYS):
            out.append(c[:len(PALETTE_KEYS)])
    return out


def load_palettes(game, pawns_path, anims_path):
    """Fills PALETTE; returns the number of recoloured mechs."""
    p = os.path.join(game or "", "scripts", "color_map.lua")
    if not (game and os.path.isfile(p) and pawns_path and anims_path):
        return 0
    with open(p, encoding="utf-8", errors="replace") as f:
        squads = squad_colors(f.read())
    if not squads or set(squads[0]) != {bytes.fromhex(k) for k in PALETTE_KEYS}:
        sys.exit("scripts/color_map.lua: not the colours this converter knows")
    shown = {n: dict(zip(squads[0], c)) for n, c in enumerate(squads)}
    # two of a squad's colours can be one RGB565 value: moved a step apart, so
    # that the engine can put another squad's colours in their places
    keys = [bytes.fromhex(k) for k in PALETTE_KEYS]
    for m in shown.values():
        have = set()
        for k in keys:
            c = m.get(k, k)
            while (c[0] >> 3, c[1] >> 2, c[2] >> 3) in have:
                c = bytes((c[0], c[1] + 4, c[2]))
            have.add((c[0] >> 3, c[1] >> 2, c[2] >> 3))
            m[k] = c
    SQUAD_COLORS.clear()
    for n in range(max(shown, default=-1) + 1):
        m = shown.get(n) or shown.get(0, {})
        SQUAD_COLORS[n] = [m.get(k, k) for k in keys]
    image = {}
    for line in open(anims_path, encoding="utf-8"):
        f = line.split()
        if len(f) > 2 and f[0] == "ANIM":
            image[f[1]] = f[2]
    for line in open(pawns_path, encoding="utf-8"):
        f = line.split()
        if len(f) < 4 or f[0] != "PAWN" or "units/player/" not in image.get(f[2], ""):
            continue
        if int(f[3]) in shown and (int(f[3]) or image[f[2]][:-4] not in PALETTE):  # RockMech (0) shares its picture with the Judo Mech (4)
            PALETTE[image[f[2]][:-4]] = shown[int(f[3])]
    return len(PALETTE)


def read_art(path):
    """pngread.read, a mech's picture in its squad's colours."""
    w, h, rgba = pngread.read(path)
    at = path.replace(os.sep, "/").find("units/player/")
    if at < 0 or not PALETTE:
        return w, h, rgba
    if path[:at].endswith("advanced/"):
        at -= len("advanced/")
    name = path[at:].replace(os.sep, "/")
    stem = max((k for k in PALETTE if name.startswith(k) and name[len(k)] in "._"), key=len, default=None)
    if stem is None:
        return w, h, rgba
    m, out = PALETTE[stem], bytearray(rgba)
    for i in range(0, len(out), 4):
        c = m.get(bytes(out[i:i + 3]))
        if c:
            out[i:i + 3] = c
    return w, h, bytes(out)


def color_images(img):
    """The squads' colours (palette/mechs: a row a squad, PALETTE_KEYS across)
    and the page Customize's boxes: hud/colors.png, one cell a squad (18 px)."""
    if not SQUAD_COLORS:
        return []
    rows = [SQUAD_COLORS[n] for n in sorted(SQUAD_COLORS)]
    out = [("palette/mechs", len(PALETTE_KEYS), len(rows), b"".join(c + b"\xff" for r in rows for c in r), None)]
    p = os.path.join(img, "units", "player", "color_boxes.png")
    if os.path.isfile(p):
        w, h, rgba = pngread.read(p)
        rgba, cells = bytes(rgba), []
        for r in rows:
            m = dict(zip([bytes.fromhex(k) for k in PALETTE_KEYS], r))
            box = b"".join(m.get(rgba[i:i + 3], rgba[i:i + 3]) + rgba[i + 3:i + 4] for i in range(0, len(rgba), 4))
            cells.append(resample(w, h, box, 18 / w))
        cw, ch = cells[0][:2]
        out.append(("hud/colors.png", cw * len(cells), ch,
                    b"".join(c[2][y * cw * 4:(y + 1) * cw * 4] for y in range(ch) for c in cells), None))
    return out


def alpha_over(dst, dw, dh, src, sw, sh, ox, oy):
    """src (RGBA bytes) over dst (bytearray RGBA) at ox, oy."""
    for y in range(sh):
        ty = y + oy
        if not 0 <= ty < dh:
            continue
        for x in range(sw):
            tx = x + ox
            if not 0 <= tx < dw:
                continue
            i, j = (y * sw + x) * 4, (ty * dw + tx) * 4
            a = src[i + 3]
            if a == 0:
                continue
            da = dst[j + 3]
            oa = a + da * (255 - a) // 255
            for c in range(3):
                dst[j + c] = (src[i + c] * a + dst[j + c] * da * (255 - a) // 255) // max(1, oa)
            dst[j + 3] = oa
FONTS = (("label", "JustinFont11Bold.ttf", 12, (0.5, 0.5), 0, 4),
         ("toast", "JustinFont11Bold.ttf", 15, (0.5, 0.5), 0, 4),  # "Pilot Found!": 95 px (VM video 2026-12-24)
         ("button", "Justin15.ttf", 22, (0.5, 0.5), -1, 4),
         ("banner", "Justin15.ttf", 28, (0.5, 0.5), -1, 4),  # the turn band: GAME OVER 163 px (measured 2026-12-22)
         # between label and button: the hangar's mech names (tester 2026-12-01:
         # "the mech name can be slightly smaller")
         ("medium", "Justin15.ttf", 17, (0.5, 0.5), -1, 4),
         # Squad Selection's names when the 17 px one is too wide (tester 2026-12-01;
         # 14: the longest name, Hazardous Mechs, fits its bar)
         ("name", "Justin15.ttf", 14, (0.5, 0.5), -1, 4),
         # objective and info texts: NunitoSans_Regular, 12 in the window
         # (fonts.lua: Objectives, TooltipText; 12 in the window); the size from
         # the widths in the picture: "Victory in" 33 px, "Destroy the A.C.I.D." 71 px
         ("small", "NunitoSans_Regular.ttf", 11, (0.5, 0.5), 0, 4),
         # the strategy screens' small texts one step up (tester 2026-12-02:
         # "slightly increase the readability of the smallest text"; the
         # shop's and the popups' text), and its bold for titles
         # the battle's button row in the game's bold (End Turn pictures 2026-12-22)
         ("smallb", "NunitoSans_Bold.ttf", 11, (0.5, 0.5), 0, 4),
         ("text", "NunitoSans_Regular.ttf", 13, (0.5, 0.5), 0, 4),
         ("textb", "NunitoSans_Bold.ttf", 13, (0.5, 0.5), 0, 4),
         # the smallest texts of Region Secured and the like one more step
         # (tester 2026-12-02: "make the smallest text on region secured
         # larger and more readable without altering the overall layout")
         ("textl", "NunitoSans_Regular.ttf", 15, (0.5, 0.5), 0, 4),
         ("textlb", "NunitoSans_Bold.ttf", 15, (0.5, 0.5), 0, 4))
FONT_FIRST, FONT_LAST = 32, 126
# more characters of the page Customize's keyboard: the strip font/KEY+, in the
# order of present/pr_font.c's table
FONT_MORE = "\u00a1\u00bf\u20ac\u00b0\u00aa\u00a8\u00b4\u00df\u00e1\u00e9\u00ed\u00f3\u00fa\u00ff\u00e7\u00f1\u00c1\u00c9\u00cd\u00d3\u00da\u0178\u00c7\u00d1"
FONTS_RELPATH = os.path.join("extracted", "resource", "fonts")
assert HEADER.size == 32 and IMAGE.size == 32 and ANIM.size == 32


def read_config_value(key):
    if not os.path.isfile(CONFIG_PATH):
        return None
    with open(CONFIG_PATH, encoding="utf-8") as f:
        for line in f:
            m = re.match(r'\s*' + key + r'\s*=\s*"(.*)"\s*$', line)
            if m:
                return m.group(1) or None
    return None


def to_rgb565_and_mask(w, h, rgba):
    pixels = bytearray(w * h * 2)
    stride = (w + 7) // 8
    mask = bytearray(stride * h)
    for y in range(h):
        row = y * w
        for x in range(w):
            i = (row + x) * 4
            r, g, b, a = rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            pixels[(row + x) * 2] = v & 0xFF
            pixels[(row + x) * 2 + 1] = v >> 8
            if a >= 128:
                mask[y * stride + x // 8] |= 0x80 >> (x % 8)
    return bytes(pixels), bytes(mask)


def wants_alpha4(w, h, rgba):
    """More than 10 % of the visible pixels (alpha >= 16) are partly transparent."""
    vis = part = 0
    for i in range(3, w * h * 4, 4):
        a = rgba[i]
        if a >= 16:
            vis += 1
            part += a < 240
    return vis > 0 and part * 10 > vis


def to_rgb565_and_alpha4(w, h, rgba):
    pixels, _ = to_rgb565_and_mask(w, h, rgba)
    stride = (w + 1) // 2
    mask = bytearray(stride * h)
    for y in range(h):
        for x in range(w):
            a = rgba[(y * w + x) * 4 + 3] >> 4
            mask[y * stride + x // 2] |= a << 4 if x % 2 == 0 else a
    return pixels, bytes(mask)


def add_location_entries(anims, locs, image):
    """Location entries that name no image (the building piece offsets
    "building_N_k") become animation entries "loc:NAME" with the offset as
    the position and the given image (the island's building sheet)."""
    for name, (x, y) in locs.items():
        if not name.endswith(".png"):
            anims["loc:" + name] = {"image": image, "x2": 2 * x, "y2": 2 * y, "frames": 0,
                                    "height": -1, "time_ms": 0xFFFF, "loop": 0xFF}


def parse_locations(lines):
    """{image: (x, y)} from probe lines "LOC IMAGE X Y"."""
    out = {}
    for line in lines:
        a = line.split()
        if len(a) == 4 and a[0] == "LOC":
            x, y = float(a[2]), float(a[3])
            if x != int(x) or y != int(y):
                raise ValueError(f"location of {a[1]} is not whole pixels: {x} {y}")
            out[a[1]] = (int(x), int(y))
    return out


def parse_anims(lines):
    """{name: dict} from probe lines "ANIM NAME IMAGE POSX POSY FRAMES ROWS TIME LOOP"."""
    out = {}
    for line in lines:
        a = line.split()
        if len(a) != 9 or a[0] != "ANIM":
            continue
        px, py, frames, height, time, loop = (float(v) for v in a[3:])
        for name, v in (("PosX", px * 2), ("PosY", py * 2), ("NumFrames", frames), ("Height", height)):
            if v != int(v):
                raise ValueError(f"anim {a[1]}: {name} is not a whole number of units: {v}")
        out[a[1]] = {"image": a[2], "x2": int(px * 2), "y2": int(py * 2),
                     "frames": max(0, int(frames)), "height": int(height),
                     "time_ms": 0xFFFF if time < 0 else int(round(time * 1000)),
                     "loop": 0xFF if loop < 0 else int(loop)}
    return out


def parse_pawns(lines):
    """{type: (image anim name, row)} from probe lines "PAWN TYPE IMAGE OFFSET"."""
    out = {}
    for line in lines:
        a = line.split()
        if len(a) == 4 and a[0] == "PAWN":
            out[a[1]] = (a[2], int(float(a[3])))
    return out


def add_pawns(anims, pawns):
    """Add "pawn:TYPE" entries to anims (in place). Returns the number added."""
    n = 0
    for typ, (name, row) in pawns.items():
        idle = name + "a" if name + "a" in anims else name
        if idle in anims:
            anims["pawn:" + typ] = dict(anims[idle], row=row)
            n += 1
        for key, suffix in (("pawn_death:", "d"), ("pawn_broken:", "_broken"), ("pawn_wbroken:", "w_broken"), ("pawn_water:", "w"),
                            ("pawn_off:", "off"),  # not powered (the satellite rocket before its launch turn)
                            ("pawn_emerge:", "e")):  # the emerge strip (scorpione: 10 frames)
            if name + suffix in anims:
                anims[key + typ] = dict(anims[name + suffix], row=row)
    return n


def pick_images(img, tiles):
    """Image names (paths below img/, '/' separated) for one island pack."""
    if tiles not in TILE_SETS:
        raise ValueError(f"unknown tile set {tiles!r}; one of {', '.join(TILE_SETS)}")
    names = []
    # measured 2026-11-03 (art_terrain.py, 141 turn pictures): when the island's
    # tile set has no file for a tile, the game draws the grass set's file
    # (acid water: tiles_grass/acid_*; sand-set water and sand: tiles_grass
    # water_* and sand_*; custom tile ground_grass); so the pack also holds
    # those grass files
    own = set(os.listdir(os.path.join(img, "combat", "tiles_" + tiles)))
    for f in sorted(os.listdir(os.path.join(img, "combat", "tiles_grass"))):
        if tiles != "grass" and f.endswith(".png") and f not in own:
            names.append("combat/tiles_grass/" + f)
    for folder in FOLDERS:
        for d, _, files in os.walk(os.path.join(img, folder)):
            for f in files:
                if not f.endswith(".png"):
                    continue
                name = os.path.relpath(os.path.join(d, f), img).replace(os.sep, "/")
                m = re.match(r"combat/tiles_([a-z]+)/", name)
                if m and m.group(1) != tiles:
                    continue
                names.append(name)
    if tiles != "snow" and os.path.isfile(os.path.join(img, "combat", "tiles_snow", "ground_0.png")):
        names.append("combat/tiles_snow/ground_0.png")  # the ground under a freeze (GcState.snow)
    return sorted(names)


def hud_tiles(img, tiles):
    """The island's floor images halved (hud/combat/tiles_SET/X.png), for the
    tile box; the grass set's for files the island's set lacks."""
    out = []
    for t in (tiles, "grass"):
        d = os.path.join(img, "combat", "tiles_" + t)
        if os.path.isdir(d):
            have = {o for _, o in out}
            out += [("combat/tiles_%s/%s" % (t, f), "hud/combat/tiles_%s/%s" % (tiles, f)) for f in sorted(os.listdir(d))
                    if re.match(r"^([a-z_]+_?[0-9]?|mountain_0_broken|ice_1_crack)\.png$", f) and "hud/combat/tiles_%s/%s" % (tiles, f) not in have]
    return out


# the statuses with a picture right of a unit's name plate (present/pr_hud.c pr_hud_status_name)
STATUS = ("massive flying armor burrow fire acid frozen shield grapple tempunit fire_immune smoke_immune guard explode water acid_water lava smoke "
          "electric_smoke forest sand tele_A tele_B psionboss hp armor_leader regen explode_leader tentacle spawnblock danger kill poweroff boss shield_heal "
          "kickoff shifty postmove doubleshot").split()


# what can stand on a tile, for the tile box (present/pr_board.c pr_board_tile_pieces): the picture and, of a strip, (frames, the
# frame shown); hud/NAME at half size
TILE_PARTS = {"combat/fire_strip4.png": (4, 0), "combat/firefront_strip4.png": (4, 0), "combat/fire_forest_strip4.png": (4, 0),
              "effects/smoke_back.png": (6, 0), "effects/smoke_front.png": (6, 0), "combat/emerge_loop.png": (6, 0),
              "combat/mine.png": (1, 0), "combat/freeze_mine.png": (1, 0), "combat/iceblock.png": (1, 0), "combat/shield2_back.png": (1, 0), "combat/shield2_front.png": (1, 0),
              "advanced/combat/groundcrack.png": (1, 0), "advanced/combat/healtile_on.png": (1, 0), "advanced/combat/healtile_off.png": (1, 0),
              "combat/tiles_snow/ground_0.png": (1, 0),  # the ground under a freeze
              "combat/pod/crashed_pod.png": (1, 0), "combat/pod/crashed_pod_ftl.png": (1, 0)}


def tile_parts(img, tiles):
    """(source, frames, frame) of TILE_PARTS, the acid pools, the mission
    structures, the tile set's debris and the environments' marks that the
    install has."""
    out = [(n,) + f for n, f in sorted(TILE_PARTS.items())] + [("combat/tiles_%s/mountain_explode.png" % tiles, 13, 12)]
    for d, rx in (("effects", r"acid_pool\d\.png"), ("combat/structures", r".*\.png"), ("advanced/combat/structures", r".*\.png"), ("combat/tiles_" + tiles, r"building_\d_tile\.png"), ("combat/tile_icon", r".*\.png"), ("advanced/combat/tile_icon", r".*\.png")):
        if os.path.isdir(os.path.join(img, d)):
            out += [(d + "/" + f, 1, 0) for f in sorted(os.listdir(os.path.join(img, d))) if re.match(rx + "$", f)]
    return [o for o in out if os.path.isfile(os.path.join(img, o[0]))]


def hud_images(img):
    """(source, pack name) of the interface images, all halved: UI_IMAGES
    under their own names; the pilot portraits (portraits/pilots/Pilot_X.png,
    not the _2 and _blink variants) and portraits/npcs/X.png under their own
    names; the mechs' icons
    without shadow (units/player/*_ns.png) as hud/units/player/*_ns.png (the
    full-size ones stay for the board)."""
    out = [(n, n) for n in UI_IMAGES if os.path.isfile(os.path.join(img, n))]
    d = os.path.join(img, "portraits", "pilots")
    if os.path.isdir(d):
        out += [("portraits/pilots/" + f,) * 2 for f in sorted(os.listdir(d))
                if re.match(r"^Pilot_[A-Za-z0-9]+\.png$", f)]
    d = os.path.join(img, "portraits", "ceo")  # the CEOs (corporations.lua CEO_Image): the speech popup
    if os.path.isdir(d):
        out += [("portraits/ceo/" + f,) * 2 for f in sorted(os.listdir(d)) if re.match(r"^ceo_[a-z]+\.png$", f)]
    d = os.path.join(img, "portraits", "npcs")  # pilots with a Portrait field (pilots.lua)
    if os.path.isdir(d):
        out += [("portraits/npcs/" + f,) * 2 for f in sorted(os.listdir(d)) if re.match(r"^[a-z]+[0-9]+\.png$", f)]
    for root in ("", "advanced/"):  # the Advanced Edition's mechs: hud/advanced/units/...
        for sub in ("player", "mission"):  # mission units: the allies' rows (Mission_Tanks)
            d = os.path.join(img, root + "units", sub)
            if os.path.isdir(d):
                out += [("%sunits/%s/%s" % (root, sub, f), "hud/%sunits/%s/%s" % (root, sub, f)) for f in sorted(os.listdir(d))
                        if f.endswith("_ns.png")]
    # the walking bomb has no _ns picture; the game shows its unit picture
    if os.path.isfile(os.path.join(img, "advanced", "units", "player", "bombling.png")):
        out.append(("advanced/units/player/bombling.png", "hud/advanced/units/player/bombling_ns.png"))
    # the Advanced Edition's pilots under the base names (the engine looks
    # them up as portraits/pilots/Pilot_X.png)
    d = os.path.join(img, "advanced", "portraits", "pilots")
    if os.path.isdir(d):
        have = {n for _, n in out}
        out += [("advanced/portraits/pilots/" + f, "portraits/pilots/" + f) for f in sorted(os.listdir(d))
                if re.match(r"^Pilot_[A-Za-z0-9]+\.png$", f) and "portraits/pilots/" + f not in have]
    return out


def full_images(img):
    """(source, pack name) of images the interface shows at their own size:
    the portraits of the weapon panel (full/portraits/...)."""
    out = []
    for root in ("", "advanced/"):  # the Advanced Edition's portraits under the base names
        for sub in ("pilots", "npcs", "enemy"):
            d = os.path.join(img, root + "portraits", sub)
            if os.path.isdir(d):
                have = {n for _, n in out}
                out += [("%sportraits/%s/%s" % (root, sub, f), "full/portraits/%s/%s" % (sub, f)) for f in sorted(os.listdir(d))
                        if re.match(r"^(Pilot_[A-Za-z0-9]+|[a-z]+[0-9]+|[A-Z][A-Za-z0-9_]+)\.png$", f)
                        and "full/portraits/%s/%s" % (sub, f) not in have]
    return out


def tinted(w, h, rgba, color):
    """The white picture in one colour (its alpha stays)."""
    out = bytearray(rgba)
    for i in range(0, len(out), 4):
        out[i:i + 3] = bytes(color)
    return w, h, bytes(out)


def outlined(w, h, rgba, color=(74, 93, 123)):
    """The image with the interface's 1-pixel blue-grey outline (the game
    draws it round every mech and status icon of its interface; End Turn
    pictures 2026-12-22, docs/research/ui-audit.md): one pixel larger on each
    side; the empty pixels beside an opaque one (4 neighbours) in color."""
    nw, nh = w + 2, h + 2
    out = bytearray(nw * nh * 4)
    for y in range(h):
        out[4 * ((y + 1) * nw + 1):4 * ((y + 1) * nw + 1 + w)] = rgba[4 * y * w:4 * (y + 1) * w]
    on = [out[i] >= 128 for i in range(3, len(out), 4)]
    for y in range(nh):
        for x in range(nw):
            i = y * nw + x
            if not on[i] and (x and on[i - 1] or x + 1 < nw and on[i + 1] or y and on[i - nw] or y + 1 < nh and on[i + nw]):
                out[4 * i:4 * i + 4] = bytes((*color, 255))
    return nw, nh, bytes(out)


def backed(img, w, h, rgba):
    """A pilot's portrait over the cockpit (portraits/pilots/back_1.png): the
    game shows the pair in the battle, the upgrades, the shop, the hangar and
    Region Secured; not on the reward cards and Promoted (docs/research/
    ui-audit.md)."""
    p = os.path.join(img, "portraits", "pilots", "back_1.png")
    if not os.path.isfile(p):
        return rgba
    bw, bh, back = read_art(p)
    if (bw, bh) != (w, h):
        return rgba
    canvas = bytearray(back)
    alpha_over(canvas, bw, bh, rgba, w, h, 0, 0)
    return bytes(canvas)


def is_pilot(name):
    return re.search(r"(^|/)portraits/(pilots|npcs)/", name) is not None


ROW_W, ROW_H = 38, 46  # a mech row's portrait place: the row's inside is 46 high


def alarm_portraits(img):
    """(source, pack name) of the pilots' second pictures: the cockpit in red
    alarm, one health left of two or more (2136 rows of the game's pictures,
    docs/research/ui-audit.md). As NAME_2.png."""
    out = []
    for root in ("", "advanced/"):
        for sub in ("pilots", "npcs"):
            d = os.path.join(img, root + "portraits", sub)
            for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
                if re.match(r"^(Pilot_[A-Za-z0-9]+|[a-z]+[0-9]+)_2\.png$", f):
                    out.append(("%sportraits/%s/%s" % (root, sub, f), "portraits/%s/%s" % (sub, f)))
    return out


def row_portrait(img, w, h, rgba, back_name="back_1.png"):
    """The battle row's portrait: the pilot at 0.62 (tester 2026-12-09:
    slightly smaller) at the foot of the row, the cockpit at 0.75 behind it
    over the row's whole height, as the game's."""
    p = os.path.join(img, "portraits", "pilots", back_name)
    if not os.path.isfile(p):
        return resample(w, h, rgba, 0.62)
    bw, bh, back = resample(*read_art(p), 0.75)
    canvas = bytearray(ROW_W * ROW_H * 4)
    alpha_over(canvas, ROW_W, ROW_H, back, bw, bh, (ROW_W - bw) // 2, ROW_H - bh)
    pw, ph, pic = resample(w, h, rgba, 0.62)
    alpha_over(canvas, ROW_W, ROW_H, pic, pw, ph, (ROW_W - pw) // 2, ROW_H - ph)
    return ROW_W, ROW_H, bytes(canvas)


# The victory scene's explosion (present/pr_victory.h, PR_BLAST_AT: the times
# of these sizes; VM video 2026-12-22 21:54:52): how many times the art's size
# in the game's 640 x 360 view.
BLAST_SIZES = (0.5, 1.15, 1.75, 2.35, 2.7, 3.25, 3.85, 4.75, 5.25, 5.7, 6.3, 6.9)
BLAST_W, BLAST_H = 500, 440  # no larger: from the bomb to the screen's far corner


def blast_quarter(w, h, rgba, f):
    """The lower right quarter of the explosion (the art is the same on both
    sides of its middle lines, between two columns and on a row) f times as
    large, nearest pixel, cut at BLAST_W x BLAST_H. The engine draws it four
    times, mirrored."""
    cx, cy = (w + 2) // 2, h // 2
    nw, nh = min(BLAST_W, int((w - cx) * f)), min(BLAST_H, int((h - cy) * f))
    out = bytearray()
    for y in range(nh):
        r = (cy + int((y + 0.5) / f)) * w
        for x in range(nw):
            k = (r + cx + int((x + 0.5) / f)) * 4
            out += rgba[k:k + 4]
    return nw, nh, bytes(out)


def victory_images(img, step):
    """The art of the victory scene (the lava set's pack only: the final
    cave's battle and the screens after it): the explosion's sizes, the light
    out of the hole at the board's size, the Earth twice its size as the
    game's, and the travelling pilot's portrait at the rows' size."""
    out = []
    d = os.path.join(img, "main_menus")
    src = os.path.join(d, "final_bomb_explosion.png")
    if not os.path.isfile(src):
        return out
    art = read_art(src)
    for k, f in enumerate(BLAST_SIZES):
        out.append(("hud/victory/blast_%02d.png" % k,) + blast_quarter(*art, f * step[0] / BOARD_STEP[0]) + (None,))
    out.append(("hud/victory/column.png",) + scale_cells(*read_art(os.path.join(d, "final_column_light.png")), 1, 1,
                                                         step[0] / BOARD_STEP[0], step[1] / BOARD_STEP[1]) + (None,))
    for f in ("planet", "planet_glow", "glow", "explosion", "lines"):
        out.append(("hud/victory/%s.png" % f,) + scale_cells(*read_art(os.path.join(d, "space_%s.png" % f)), 1, 1, 2, 2) + (None,))
    w, h, rgba = read_art(os.path.join(img, "effects", "timetravel_portrait.png"))  # 10 pictures; its later ones have the empty cockpit in them
    fw = w // 10
    for k in range(10):
        one = b"".join(bytes(rgba[(y * w + k * fw) * 4:(y * w + (k + 1) * fw) * 4]) for y in range(h))
        pw, ph, pic = resample(fw, h, one, 0.75)
        canvas = bytearray(ROW_W * ROW_H * 4)
        alpha_over(canvas, ROW_W, ROW_H, pic, pw, ph, (ROW_W - pw) // 2, ROW_H + 1 - ph)
        out.append(("hud/victory/travel_%d.png" % k, ROW_W, ROW_H, bytes(canvas), None))
    return out


def resample(w, h, rgba, f):
    """The image f times as large (f < 1 smaller): each new pixel averages
    4 x 4 sample points (colour weighted by alpha). Returns (w, h, rgba)."""
    nw, nh = max(1, round(w * f)), max(1, round(h * f))
    out = bytearray(nw * nh * 4)
    for y in range(nh):
        for x in range(nw):
            r = g = b = a = 0
            for j in range(4):
                sy = min(h - 1, int((y + (j + 0.5) / 4) / f))
                for i in range(4):
                    sx = min(w - 1, int((x + (i + 0.5) / 4) / f))
                    k = (sy * w + sx) * 4
                    al = rgba[k + 3]
                    r += rgba[k] * al
                    g += rgba[k + 1] * al
                    b += rgba[k + 2] * al
                    a += al
            o = (y * nw + x) * 4
            if a:
                out[o:o + 4] = bytes((r // a, g // a, b // a, a // 16))
    return nw, nh, bytes(out)


# The board's tile step at the game's own size (pixels per half tile).
BOARD_STEP = (28, 21)


def board_steps(text):
    """--board-scale: "5/4" -> the tile step (35, 26): the x step exact, the y
    step rounded down to whole pixels (the art is scaled to the steps, so the
    tiles still meet). "1" -> (28, 21)."""
    num, _, den = text.partition("/")
    f = int(num) / int(den or 1)
    if not 1 <= f <= 2:
        raise ValueError("board scale must be from 1 to 2")
    return int(BOARD_STEP[0] * f), int(BOARD_STEP[1] * f)


def scale_cells(w, h, rgba, cols, rows, fx, fy):
    """The image with each of its cols x rows cells (animation frames, colour
    rows) scaled to round(cell * f) pixels: nearest pixel, so the art stays
    sharp. Returns (w, h, rgba)."""
    # a strip whose width does not divide by its frames (mech_laser_a.png:
    # 173 for 4): the frame is the floor (43, the width of the single image
    # mech_laser.png), the leftover column is not part of a frame (tester
    # 2026-11-23: the Laser Mech showed as 4 copies)
    if w < cols:
        cols = 1
    if h % rows:
        rows = 1
    cw, ch = w // cols, h // rows
    ncw, nch = max(1, round(cw * fx)), max(1, round(ch * fy))
    nw, nh = ncw * cols, nch * rows
    out = bytearray(nw * nh * 4)
    xmap = [min(cw - 1, int((x + 0.5) * cw / ncw)) for x in range(ncw)]
    for r in range(rows):
        for y in range(nch):
            sy = r * ch + min(ch - 1, int((y + 0.5) * ch / nch))
            src = sy * w * 4
            dst = (r * nch + y) * nw * 4
            for c in range(cols):
                base = src + c * cw * 4
                d = dst + c * ncw * 4
                for x in range(ncw):
                    k = base + xmap[x] * 4
                    out[d + x * 4:d + x * 4 + 4] = rgba[k:k + 4]
    return nw, nh, bytes(out)


def image_cells(anims):
    """{image name: (frames, rows)}: the largest frame count and row count
    that an animation entry gives the image."""
    cells = {}
    for a in anims.values():
        f, r = cells.get(a["image"], (1, 1))
        cells[a["image"]] = (max(f, a["frames"] or 1), max(r, a["height"] if a["height"] and a["height"] > 0 else 1))
    return cells


def scale_round(v, f):
    """v * f to the nearest whole number, halves away from zero."""
    x = v * f
    return int(x + 0.5) if x >= 0 else -int(-x + 0.5)


SHELL_TURNS = 16  # the artillery shells' directions (22.5 degrees apart)


def rotate(w, h, rgba, deg):
    """The image turned deg degrees clockwise about its centre, on a canvas
    that holds it all; each pixel averages 4 x 4 sample points (colour
    weighted by alpha). Returns (w, h, rgba)."""
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    nw = int(math.ceil(abs(w * c) + abs(h * s) - 1e-9))
    nh = int(math.ceil(abs(w * s) + abs(h * c) - 1e-9))
    nw += (nw - w) % 2  # keep the centre on the same half pixel
    nh += (nh - h) % 2
    out = bytearray(nw * nh * 4)
    for y in range(nh):
        for x in range(nw):
            r = g = b = al = 0
            for j in range(4):
                for i in range(4):
                    px, py = x + (i + 0.5) / 4 - nw / 2, y + (j + 0.5) / 4 - nh / 2
                    # the source point: the inverse turn
                    sx, sy = int(math.floor(px * c + py * s + w / 2)), int(math.floor(-px * s + py * c + h / 2))
                    if 0 <= sx < w and 0 <= sy < h:
                        k = (sy * w + sx) * 4
                        t = rgba[k + 3]
                        r += rgba[k] * t
                        g += rgba[k + 1] * t
                        b += rgba[k + 2] * t
                        al += t
            if al:
                o = (y * nw + x) * 4
                out[o:o + 4] = bytes((r // al, g // al, b // al, al // 16))
    return nw, nh, bytes(out)


def region_places(game):
    """{piece: (x, y)}: the island map's region pieces (img/strategy/islands/
    island_N_M.png) at their places on the island, from the install's
    scripts/islands.lua (Region_Data[...] = RegionInfo(Point(x, y), ...)).
    Empty without the install."""
    path = os.path.join(game or "", "scripts", "islands.lua")
    if not game or not os.path.isfile(path):
        return {}
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    return {m[0]: (int(m[1]), int(m[2])) for m in
            re.findall(r'Region_Data\[\s*"(island_\d+_\d+)"\s*\]\s*=\s*RegionInfo\(\s*Point\(\s*(-?\d+)\s*,\s*(-?\d+)', text)}


def emitter_images(game):
    """The images of the game's particle emitters (scripts/emitters.lua,
    image = "..."): they turn (random_rot, rot_speed), so they get turned
    copies like the shells. Empty without the install."""
    path = os.path.join(game or "", "scripts", "emitters.lua")
    if not game or not os.path.isfile(path):
        return set()
    with open(path, encoding="utf-8", errors="replace") as f:
        return set(re.findall(r'image\s*=\s*"([^"]+\.png)"', f.read()))


def shell_turns(name, w, h, rgba, extra=()):
    """(pack name, w, h, rgba) of an artillery shell's turned copies
    (effects/shotup_*.png, drawn pointing up): NAME@K turned K x 22.5
    degrees clockwise, K 1 to 15. The game turns the shell along its arc
    (comparison video 0601_026, 2026-11-11: nose up-right on the climb,
    level at the top, nose down at the end); the engine does not rotate.
    The Advanced Edition's shells and the Artillery Mech's own shot too
    (preview recording 2026-12-21, Ranged_Wide)."""
    if not re.match(r"^((advanced/)?effects/(shotup|upshot)_[^/]*|effects/shot_artimech)\.png$", name) and name not in extra:
        return []
    return [("%s@%d" % (name, k),) + rotate(w, h, rgba, k * 360.0 / SHELL_TURNS) for k in range(1, SHELL_TURNS)]


def mirrored(w, h, rgba):
    """The image, left to right."""
    out = bytearray()
    for y in range(h):
        for x in range(w - 1, -1, -1):
            out += rgba[(y * w + x) * 4:(y * w + x) * 4 + 4]
    return bytes(out)


def half_size(w, h, rgba):
    """(w // 2, h // 2, rgba): the pixels at odd x and y."""
    hw, hh = w // 2, h // 2
    out = bytearray(hw * hh * 4)
    for y in range(hh):
        for x in range(hw):
            i = ((2 * y + 1) * w + 2 * x + 1) * 4
            out[(y * hw + x) * 4:(y * hw + x) * 4 + 4] = rgba[i:i + 4]
    return hw, hh, bytes(out)


def font_image(font, size, phase, tracking=0, ss=1, chars=None, spare=None):
    """A glyph strip for ASCII 32 to 126: one cell per character, all cells
    as wide as the widest glyph. Row 0 holds the advance of each glyph in
    the red channel of its cell's first pixel (mask off); the glyph rows
    follow, white, from the ascent line down. Returns (w, h, rgba, cell
    width, ascent)."""
    glyphs = []
    for c in chars or map(chr, range(FONT_FIRST, FONT_LAST + 1)):
        if spare is None or ord(c) in font.cmap:
            glyphs.append(ttf.glyph(font, c, size, phase, ss))
            continue
        adv, rows = ttf.glyph(spare, c, size, phase, ss)  # on this font's baseline, in its rows
        up = round(spare.ascent * size / spare.upem) - round(font.ascent * size / font.upem)
        rows = rows[up:] if up > 0 else [[0] * max(adv, 1)] * -up + rows
        glyphs.append((adv, rows[:len(ttf.glyph(font, "E", size, phase, ss)[1])]))
    glyphs = [(max(0, a + tracking), rows) for a, rows in glyphs]
    cw = max(max((len(r) for r in rows), default=1) for _, rows in glyphs)
    cw = max(cw, max(a for a, _ in glyphs), 1)
    lh = max(len(rows) for _, rows in glyphs)
    n = len(glyphs)
    w, h = n * cw, lh + 1
    rgba = bytearray(w * h * 4)
    for k, (adv, rows) in enumerate(glyphs):
        i = (k * cw) * 4
        rgba[i] = min(adv, 31) << 3  # 5 bits of red: 0 to 31
        for y, row in enumerate(rows):
            for x, v in enumerate(row):
                if v:
                    j = ((y + 1) * w + k * cw + x) * 4
                    rgba[j:j + 4] = bytes((255, 255, 255, min(255, round(v * 255))))
    asc = round(font.ascent * size / font.upem)
    return w, h, bytes(rgba), cw, asc


def add_fonts(images, anims, fonts_dir):
    """The FONTS as images font/KEY and animation entries font:KEY (frame
    width: the cell; x2: the ascent in pixels). Fonts not in the install
    are skipped."""
    spare = None  # a character that a font has not (Justin15: the diaeresis)
    if os.path.isfile(os.path.join(fonts_dir, "NunitoSans_Regular.ttf")):
        with open(os.path.join(fonts_dir, "NunitoSans_Regular.ttf"), "rb") as f:
            spare = ttf.Font(f.read())
    for key, fname, size, phase, tracking, ss in FONTS:
        path = os.path.join(fonts_dir, fname)
        if not os.path.isfile(path):
            continue
        with open(path, "rb") as f:
            font = ttf.Font(f.read())
        w, h, rgba, cw, asc = font_image(font, size, phase, tracking, ss)
        name = "font/" + key
        images.append((name, w, h, rgba, None))
        anims["font:" + key] = {"image": name, "x2": asc, "y2": 0, "frames": FONT_LAST - FONT_FIRST + 1,
                                "time_ms": 0xFFFF, "height": -1, "loop": 0xFF}
        w, h, rgba, cw, asc = font_image(font, size, phase, tracking, ss, FONT_MORE, spare)
        images.append((name + "+", w, h, rgba, None))
        anims["font:" + key + "+"] = dict(anims["font:" + key], image=name + "+", frames=len(FONT_MORE))


def own_tile_set(anims, names, tiles):
    """The animation table names the grass tiles' pictures (Water, TileDestroyed,
    mountain and building strips). The game takes the island's own picture of
    the same name; without this the entry was dropped, and water on three
    islands had no ripples. In place; returns the number changed."""
    n = 0
    for a in anims.values():
        head, sep, tail = a["image"].partition("combat/tiles_grass/")
        own = "%scombat/tiles_%s/%s" % (head, tiles, tail)
        if sep and tiles != "grass" and own in names:
            a["image"] = own
            n += 1
    return n


def write_pack(images, anims):
    """images: [(name, w, h, rgba, location or None)], anims: {name: dict}.
    Returns (pack bytes, report dict)."""
    images = sorted(images, key=lambda e: e[0].encode())
    for a, b in zip(images, images[1:]):
        if a[0] == b[0]:  # the engine refuses the whole pack ("bad or unsorted name")
            raise ValueError("two images named " + a[0])
    index = {e[0]: i for i, e in enumerate(images)}
    used = sorted((n for n, a in anims.items() if a["image"] in index), key=str.encode)
    strings = bytearray()
    name_off = {}
    for n in [e[0] for e in images] + used:
        if n not in name_off:
            name_off[n] = len(strings)
            strings += n.encode() + b"\0"
    img_table = HEADER.size
    anim_table = img_table + IMAGE.size * len(images)
    str_off = anim_table + ANIM.size * len(used)
    offset = str_off + len(strings)
    offset += -offset % 4
    tables, blobs = [], []
    alpha4_count = 0
    for name, w, h, rgba, loc in images:
        alpha4 = wants_alpha4(w, h, rgba)
        pixels, mask = (to_rgb565_and_alpha4 if alpha4 else to_rgb565_and_mask)(w, h, rgba)
        mask_off = offset + len(pixels) + (-len(pixels) % 4)
        lx, ly = loc if loc else (0, 0)
        flags = (FLAG_LOCATION if loc else 0) | (FLAG_ALPHA4 if alpha4 else 0)
        alpha4_count += alpha4
        tables.append(IMAGE.pack(name_off[name], w, h, lx, ly, flags, 0,
                                 offset, mask_off, 0, 0))
        blobs += [pixels, b"\0" * (-len(pixels) % 4), mask, b"\0" * (-len(mask) % 4)]
        offset = mask_off + len(mask) + (-len(mask) % 4)
    split = 0
    for n in used:
        a = anims[n]
        w = images[index[a["image"]]][1]
        fw = w // a["frames"] if a["frames"] and a["frames"] > 1 and w >= a["frames"] else 0
        split += fw > 0
        tables.append(ANIM.pack(name_off[n], index[a["image"]], a["x2"], a["y2"], a["frames"], fw,
                                a["time_ms"], a["height"], a["loop"], a.get("row", 0), 0, 0, 0))
    head = HEADER.pack(MAGIC, VERSION, len(images), len(used), img_table, anim_table, str_off, len(strings))
    pad = b"\0" * (-(str_off + len(strings)) % 4)
    data = head + b"".join(tables) + bytes(strings) + pad + b"".join(blobs)
    report = {"images": len(images), "anims": len(used), "anims_without_image": len(anims) - len(used),
              "anims_split": split, "located": sum(1 for e in images if e[4]), "alpha4": alpha4_count, "bytes": len(data)}
    return data, report


def synthetic():
    """A small pack with made-up art (test input; no game data)."""
    def rgba(w, h, seed):
        out = bytearray()
        for y in range(h):
            for x in range(w):
                out += bytes(((x * 40 + seed) & 255, (y * 50) & 255, seed & 255, 255 if (x + y) % 3 else 0))
        return out
    half = bytearray(rgba(3, 2, 30))
    for i in range(3, len(half), 4):
        half[i] = 0x80  # partly transparent: a 4-bit alpha mask
    front = bytearray(rgba(8, 2, 230))
    front[4 + 3] = 0  # pixel (1, 0) clear: the back fire layer shows there
    images = [("combat/tiles_grass/acid_0.png", 2, 2, rgba(2, 2, 55), (-28, 1)),
              ("effects/acid_pool0.png", 3, 2, bytes(half), (-1, 0)),
              ("combat/tiles_test/ground_0.png", 4, 3, rgba(4, 3, 7), (-28, 1)),
              ("units/test/walker.png", 6, 4, rgba(6, 4, 99), None),
              ("effects/test/boom.png", 9, 1, rgba(9, 1, 200), None),
              ("combat/fire_strip4.png", 8, 2, rgba(8, 2, 140), None),          # 4 frames of 2 x 2
              ("combat/fire_forest_strip4.png", 8, 2, rgba(8, 2, 170), None),
              ("combat/firefront_strip4.png", 8, 2, front, None),
              ("combat/tiles_test/mountain_explode.png", 26, 1, rgba(26, 1, 77), None),  # 13 frames of 2 x 1
              ("combat/structures/str_test1_on.png", 2, 1, rgba(2, 1, 90), (-2, -1)),
              ("combat/structures/str_test1_broken.png", 2, 1, rgba(2, 1, 250), (-2, -1)),
              ("zz_test/on_the_face.png", 6, 4, rgba(6, 4, 210), (-3, 12))]  # inside a tile's face
    anims = {"Walker": {"image": "units/test/walker.png", "x2": -15, "y2": 4, "frames": 3,
                        "height": 1, "time_ms": 300, "loop": 1},
             "Boom": {"image": "effects/test/boom.png", "x2": 0, "y2": 0, "frames": 2,
                      "height": -1, "time_ms": 0xFFFF, "loop": 0xFF},
             "Missing": {"image": "units/none.png", "x2": 0, "y2": 0, "frames": 1,
                         "height": -1, "time_ms": 100, "loop": 0}}
    # tile effects as in the game's table (offset (-31, -6), 4 frames, 0.19 s, loop)
    if "Mech_TimeTravel" in anims:  # its Lengths (animations.lua): 80 ms; the first picture's 3.06 s: pr_anim_lost
        anims["Mech_TimeTravel"]["time_ms"] = 80
    for name, image in (("FireBack", "combat/fire_strip4.png"), ("FireForest", "combat/fire_forest_strip4.png"),
                        ("FireFront", "combat/firefront_strip4.png")):
        anims[name] = {"image": image, "x2": -62, "y2": -12, "frames": 4, "height": -1, "time_ms": 190, "loop": 1}
    anims["Water"] = {"image": "combat/tiles_test/mountain_explode.png", "x2": -56, "y2": 2, "frames": 13,
                      "height": -1, "time_ms": 400, "loop": 1}
    anims["SmokeBack"] = {"image": "combat/tiles_test/mountain_explode.png", "x2": -46, "y2": 0, "frames": 13,
                          "height": -1, "time_ms": 400, "loop": 1}
    images.append(("combat/tiles_test/building_sheet.png", 6, 2, rgba(6, 2, 120), None))
    add_location_entries(anims, {"building_1_0": (-1, -3), "building_2_0": (-4, -2), "building_2_1": (2, -1),
                                 "x.png": (0, 0)}, "combat/tiles_test/building_sheet.png")
    anims["Shield_Emerge"] = {"image": "units/test/walker.png", "x2": -15, "y2": 4, "frames": 3,
                              "height": 2, "time_ms": 60, "loop": 0}
    for name, ms in (("Hold_1", 60), ("Hold_1_Emerge", 60), ("Hold_Off", 120), ("Hold_Break", 100), ("IceBlock_Death", 60), ("IceBlock_Emerge", 60)):  # a web; ice
        anims[name] = dict(anims["Shield_Emerge"], time_ms=ms)
    anims["Walker"]["height"] = 2
    add_pawns(anims, {"TestWalker2": ("Walker", 1)})
    return write_pack(images, anims)


def synthetic_mech():
    """A made-up mech for the test of data/gd_colors.c: its pictures in squad
    1's colours, and as want/... in squad 0's, made by this converter."""
    keys = [bytes.fromhex(k) for k in PALETTE_KEYS]
    # full RGB565 values, as the game's screen has them
    squads = [[bytes(v & m | v >> s for v, m, s in (((n * 40 + 17 * k) % 256, 0xF8, 5), ((n * 90 + 29 * k) % 256, 0xFC, 6),
                                                    ((255 - n * 60 - 23 * k) % 256, 0xF8, 5))) for k in range(8)] for n in range(3)]
    w, h = 24, 20
    base = [None if (x - 12) ** 2 + (y - 10) ** 2 > 90 else keys[(x // 3 + y // 2) % 8] if (x * y) % 11 else b"\x42\x82\xc6"
            for y in range(h) for x in range(w)]

    def paint(n):
        m = dict(zip(keys, squads[n]))
        return b"".join(b"\0\0\0\0" if c is None else m.get(c, c) + b"\xff" for c in base)
    images = [("palette/mechs", 8, 3, b"".join(c + b"\xff" for r in squads for c in r), None)]
    for pre, n in (("", 1), ("want/", 0)):
        p = paint(n)
        images += [(pre + "units/player/mech_t%s.png" % s,) + scale_cells(w, h, p, 1, 1, 8 / 7, 24 / 21) + (None,) for s in ("", "_a", "_ns")]
        images += [(pre + "hud/units/player/mech_t_ns.png",) + outlined(*resample(w, h, p, HUD_SCALE / 2)) + (None,),
                   (pre + "row/units/player/mech_t_ns.png",) + outlined(*resample(w, h, p, HUD_SCALE / 2 * 1.2)) + (None,),
                   (pre + "hudbig/mech/TMech.png",) + resample(w, h, p, 1.75) + (None,)]
    p = paint(1)
    images += [("src/units/player/mech_t_ns.png", w, h, p, None), ("src/mech/TMech.png", w, h, p, None),
               ("units/player/mech_two.png", w, h, p, None)]  # another mech: it stays
    anims = {"MechT": {"image": "units/player/mech_t_a.png", "x2": 0, "y2": 0, "frames": 1, "height": -1, "time_ms": 100, "loop": 1}}
    add_pawns(anims, {"TMech": ("MechT", 1)})
    return write_pack(images, anims)


def advanced_images(anims, img):
    """An animation of the Advanced Edition names its image as if it were in the
    base folder (ExploRainingB, the armoured train): the file is under advanced/."""
    n = 0
    for a in anims.values():
        if not os.path.isfile(os.path.join(img, a["image"])) and os.path.isfile(os.path.join(img, "advanced", a["image"])):
            a["image"] = "advanced/" + a["image"]
            n += 1
    return n


def build(args):
    work = args.work_path or read_config_value("work_path")
    if not work:
        sys.exit("No work path. Set work_path in config/local.toml or pass --work-path.")
    out_dir = os.path.abspath(os.path.join(work, "pack"))
    if out_dir.startswith(REPO_ROOT + os.sep):
        sys.exit("The work path is inside the repository. Choose a folder outside it.")
    img = os.path.join(work, IMG_RELPATH)
    if not os.path.isdir(img):
        sys.exit("No extracted art. Run: python3 tools/convert/resdat.py extract")
    with open(args.locations, encoding="utf-8") as f:
        locs = parse_locations(f)
    with open(args.anims, encoding="utf-8") as f:
        anims = parse_anims(f)
    print("squad colours: %d mechs" % load_palettes(args.game_path or read_config_value("game_path"), args.pawns, args.anims))
    if args.pawns:
        with open(args.pawns, encoding="utf-8") as f:
            add_pawns(anims, parse_pawns(f))
    advanced_images(anims, img)
    # the squad screens' larger mechs (tester 2026-11-29: "mechs can be made
    # larger"; no scaling on the device): each player mech's first frame of
    # its idle strip, 1.75 times, as hudbig/mech/TYPE.png
    big_mechs = []
    for key, a in anims.items():
        if not key.startswith("pawn:") or not ("units/player/" in a["image"]):
            continue
        src = os.path.join(img, a["image"])
        if not os.path.isfile(src):
            continue
        w, h, rgba = read_art(src)
        frames = a["frames"] if a.get("frames") and a["frames"] > 1 and w >= a["frames"] else 1
        rows = a["height"] if a.get("height") and a["height"] > 0 and h % a["height"] == 0 else 1
        fw, fh, row = w // frames, h // rows, min(a.get("row", 0) or 0, rows - 1)
        crop = bytearray(fw * fh * 4)
        for y in range(fh):
            s0 = ((row * fh + y) * w) * 4
            crop[y * fw * 4:(y + 1) * fw * 4] = rgba[s0:s0 + fw * 4]
        big_mechs.append(("hudbig/mech/" + key[5:] + ".png",) + resample(fw, fh, bytes(crop), 1.75) + (None,))
        if SQUAD_COLORS:  # the game's own size, for another squad's colours (data/gd_colors.c)
            big_mechs.append(("src/mech/" + key[5:] + ".png", fw, fh, bytes(crop), None))
            ns = re.sub(r"(_a)?\.png$", "_ns.png", a["image"])
            if os.path.isfile(os.path.join(img, ns)) and not any(e[0] == "src/" + ns for e in big_mechs):
                big_mechs.append(("src/" + ns,) + read_art(os.path.join(img, ns)) + (None,))
    big_mechs += color_images(img)
    # the world map's island panel (game video 2026-12-23 14:50:14): the Vek
    # types and the leader as small outlined pictures, the environment's block
    for key, a in anims.items():
        # every unit type that is no mech (2026-12-25: the name plate's picture too)
        m = re.match(r"^pawn:(\w+)$", key)
        src = os.path.join(img, a["image"])
        if not m or not os.path.isfile(src):
            continue
        # a unit in the players' folder has its small picture in the files (NAME_ns.png); the
        # Arachnoid has none
        if "units/player/" in a["image"] and os.path.isfile(os.path.join(img, re.sub(r"(_a)?\.png$", "_ns.png", a["image"]))):
            continue
        w, h, rgba = read_art(src)
        frames = a["frames"] if a.get("frames") and a["frames"] > 1 and w >= a["frames"] else 1
        rows = a["height"] if a.get("height") and a["height"] > 0 and h % a["height"] == 0 else 1
        fw, fh, row = w // frames, h // rows, min(a.get("row", 0) or 0, rows - 1)
        px = [(x, y) for y in range(fh) for x in range(fw) if rgba[((row * fh + y) * w + x) * 4 + 3] > 127]
        if not px:
            continue
        x0, x1 = min(p[0] for p in px), max(p[0] for p in px) + 1
        y0, y1 = min(p[1] for p in px), max(p[1] for p in px) + 1
        cut = b"".join(rgba[((row * fh + y) * w + x0) * 4:((row * fh + y) * w + x1) * 4] for y in range(y0, y1))
        r = resample(x1 - x0, y1 - y0, cut, min(0.75, 24 / (x1 - x0), 24 / (y1 - y0)))
        big_mechs.append(("hudscan/" + m.group(1) + ".png",) + outlined(*r) + (None,))
    for n in ("grass", "sand", "snow", "acid"):
        src = os.path.join(img, "strategy", "corp", n + "_env.png")
        if os.path.isfile(src):
            big_mechs.append(("hud/strategy/env_%s.png" % n,) + resample(*read_art(src), 0.68) + (None,))
    for n in ("random", "custom"):  # Squad Selection's shapes of the Random and the Custom Squad
        for k in (1, 2, 3):
            src = os.path.join(img, "advanced", "units", "player", "%s%d_ns.png" % (n, k))
            if os.path.isfile(src):
                big_mechs.append(("hudbig/mech/%s%d.png" % (n, k),) + resample(*read_art(src), 1.75) + (None,))
    sheet = "combat/tiles_%s/building_sheet.png" % args.tiles
    if not os.path.isfile(os.path.join(img, sheet)):
        sheet = "combat/tiles_grass/building_sheet.png"
    add_location_entries(anims, locs, sheet)
    images = []
    images.extend(big_mechs)
    turned = emitter_images(read_config_value("game_path"))
    # --board-scale: the board's art (tiles, units, effects) larger, with its
    # offsets; the interface images and the fonts keep their size
    step = board_steps(args.board_scale)
    fx, fy = step[0] / BOARD_STEP[0], step[1] / BOARD_STEP[1]
    own_tile_set(anims, set(pick_images(img, args.tiles)), args.tiles)  # before the scale: its frames and places are the board's too
    cells = image_cells(anims)
    # images that the engine cuts into frames itself (present/pr_board.c)
    def forced_cols(name, w):
        base = name.rsplit("/", 1)[-1]
        if base.startswith("building_sheet"):
            return 3          # PR_SHEET_PARTS
        if base == "mountain_explode.png":
            return 13         # PR_RUBBLE_FRAMES
        if base == "building_collapse.png":
            return 12         # PR_COLLAPSE_FRAMES
        return None
    board_names = set()
    for name in pick_images(img, args.tiles):
        w, h, rgba = read_art(os.path.join(img, name))
        loc = locs.get(name)
        if step != BOARD_STEP:
            cols, rows = cells.get(name, (1, 1))
            cols = forced_cols(name, w) or cols
            w, h, rgba = scale_cells(w, h, rgba, cols, rows, fx, fy)
            if loc:
                loc = (scale_round(loc[0], fx), scale_round(loc[1], fy))
        board_names.add(name)
        images.append((name, w, h, rgba, loc))
        images += [t + (None,) for t in shell_turns(name, w, h, rgba, turned)]
        m = re.match(r"combat/artillery_icon_(up|down)\.png$", name)
        for d in range(4) if m else ():  # one place per direction; up and right are mirrored
            at = locs.get("combat/artillery_icon_%s_%d" % (m.group(1), d))
            if at:
                turn = mirrored(w, h, rgba) if d < 2 else rgba
                if step != BOARD_STEP:
                    at = (scale_round(at[0], fx), scale_round(at[1], fy))
                images.append(("combat/artillery_icon_%s_%d.png" % (m.group(1), d), w, h, turn, at))
    if step != BOARD_STEP:
        for a in anims.values():
            if a["image"] in board_names:
                a["x2"], a["y2"] = scale_round(a["x2"], fx), scale_round(a["y2"], fy)
    # the engine reads the tile step from this entry (present/pr_board.c);
    # a pack without it has the game's own size
    first = min(board_names, key=str.encode) if board_names else None
    if first:
        anims["meta:board_step"] = dict(image=first, x2=step[0] * 2, y2=step[1] * 2, frames=0, time_ms=0xFFFF,
                                        height=-1, loop=0xFF)
    # the interface images: the window's art (twice the 1:1 layout) at
    # HUD_SCALE / 2; the weapon panel's portraits and weapon icons (shown at
    # their own size in the 1:1 layout) at HUD_SCALE
    for name, out in hud_images(img) + hud_tiles(img, args.tiles):
        w, h, rgba = read_art(os.path.join(img, name))
        if is_pilot(out):
            rgba = backed(img, w, h, rgba)
        r = resample(w, h, rgba, HUD_SCALE / 2)
        if out.startswith("hud/") and out.endswith("_ns.png"):
            r = outlined(*r)
        images.append((out,) + r + (None,))
    done = {im[0]: k for k, im in enumerate(images)}
    for name, frames, frame in tile_parts(img, args.tiles):
        w, h, rgba = read_art(os.path.join(img, name))
        fw = w // frames
        one = b"".join(bytes(rgba[(y * w + fw * frame) * 4:(y * w + fw * (frame + 1)) * 4]) for y in range(h))
        entry = ("hud/" + name,) + resample(fw, h, one, HUD_SCALE / 2) + (None,)
        if entry[0] in done:
            images[done[entry[0]]] = entry
        else:
            images.append(entry)
    # the unit box's status icons with their outline, the game's own size
    d = os.path.join(img, "combat", "icons")
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if re.match(r"^icon_(move|%s|arrow_[0-3])\.png$" % "|".join(STATUS), f):
            images.append(("hudol/combat/icons/" + f,) + outlined(*read_art(os.path.join(d, f))) + (None,))
    # the Advanced Edition's: the walking bomb, Boost, Vek Mites, the pilots' level skills
    for n in ["tempunit", "boosted", "boosted_ari", "movedown", "infected", "crack", "fire_psion", "spider_psion"] + ["Pilot_" + s for s in ("Opener", "Closer", "Thick", "Adrenaline", "Pain", "Regen", "Conservative")]:
        f = os.path.join(img, "advanced", "combat", "icons", "icon_%s.png" % n)
        if os.path.isfile(f):
            images.append(("hudol/combat/icons/icon_%s.png" % n,) + outlined(*read_art(f)) + (None,))
    # the achievement icons (64 x 64, a _gray / _Gray copy for the locked
    # ones) for the achievement list (tester 2026-11-28: "the achievement list
    # from the game"): 36 x 36, as ach/NAME.png; the coins of the hangar
    for ad in ("achievements", "advanced/achievements"):
        d = os.path.join(img, ad)
        if os.path.isdir(d):
            for f in sorted(os.listdir(d)):
                if f.endswith(".png"):
                    w, h, rgba = read_art(os.path.join(d, f))
                    if f == "Squad_Cataclysm_Gray_2.png":  # the third one's grey copy (looked at), misnamed
                        f = "Squad_Cataclysm_3_Gray.png"
                    images.append(("ach/" + f,) + resample(w, h, rgba, 36 / 64) + (None,))
    # the main menu's art: the
    # backdrop layers and the title at 1.32 (the game's 1.48 of a 960 x 540
    # view, on our 480 rows)
    for f in ("bg0.png", "bg1.png", "bg2.png", "bg3.png", "title_large.png", "title_large_jp.png"):  # the second title: the game in Japanese
        src = os.path.join(img, "main_menus", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/main_menus/" + f,) + resample(w, h, rgba, 0.66 if f.endswith("_jp.png") else 1.32) + (None,))  # the file has twice the size
    src = os.path.join(img, "main_menus", "space_stars.png")  # behind the victory page and the credits (opaque)
    if os.path.isfile(src):
        images.append(("hud/main_menus/space_stars.png",) + resample(*read_art(src), 4 / 3) + (None,))
    if args.tiles == "lava":
        images += victory_images(img, step)
    # the squad screen's hangar
    # and the mechs' platforms on its three pads
    for f in ("hangar_main.png", "hangar_platform.png", "hangar_platform_L.png", "hangar_platform_R.png", "hangar_platform_mask.png"):
        src = os.path.join(img, "strategy", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/strategy/" + f,) + resample(w, h, rgba, 1.32) + (None,))
    # the sky behind it, seen through the bay and the open pads (the two parts'
    # places: matched to game video 2026-12-22)
    for k in ("top", "bottom"):
        src = os.path.join(img, "strategy", "hangar_sky_%s.png" % k)
        if os.path.isfile(src):
            images.append(("hud/strategy/hangar_sky_%s.png" % k,) + resample(*read_art(src), 1.32) + (None,))
    src = os.path.join(img, "strategy", "hangar_platform_shadow.png")  # 13 pictures: one a pixel of the platform's way down
    if os.path.isfile(src):
        w, h, rgba = read_art(src)
        fw = w // 13
        for k in range(13):
            one = b"".join(bytes(rgba[(y * w + k * fw) * 4:(y * w + (k + 1) * fw) * 4]) for y in range(h))
            images.append(("hud/strategy/hangar_shadow_%02d.png" % k,) + resample(fw, h, one, 1.32) + (None,))
    # the maps' lower left: the squad on small
    # platforms (the game's controller layout, VM picture snap_181705)
    src = os.path.join(img, "strategy", "hangar_platform.png")
    if os.path.isfile(src):
        w, h, rgba = read_art(src)
        images.append(("hud/strategy/hangar_platform_s.png",) + resample(w, h, rgba, 0.92) + (None,))
    src = os.path.join(img, "strategy", "hangar_lights.png")  # the four lights round a platform
    if os.path.isfile(src):
        images.append(("hud/strategy/hangar_lights.png",) + resample(*tinted(*read_art(src), (202, 146, 33)), 1.32) + (None,))
        images.append(("hud/strategy/hangar_lights_red.png",) + resample(*tinted(*read_art(src), (245, 58, 58)), 1.32) + (None,))
    # the briefing's signs beside the threat line, its objectives' outlined
    # reward icons and the environments' tile icons (0.75: the game's size)
    for f, out, col in [("warning_symbol", "threat_easy", (74, 74, 247)), ("warning_symbol", "threat_hard", (247, 81, 74))] + [
            (n + "_off",) * 2 + (None,) for n in ("star", "power", "core", "pod")]:
        src = os.path.join(img, "ui", f + ".png")
        if os.path.isfile(src):
            art = read_art(src)
            images.append(("brief/" + out + ".png",) + resample(*(tinted(*art, col) if col else art), 0.75) + (None,))
    seen = set()
    for ad in ("combat", "advanced/combat"):
        d = os.path.join(img, ad, "tile_icon")
        for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
            if f.startswith("tile_") and f.endswith(".png") and f not in seen:
                seen.add(f)
                images.append(("brief/" + f,) + resample(*tinted(*read_art(os.path.join(d, f)), (247, 247, 74)), 0.75) + (None,))
    # the strategy screens' backdrop (tiled behind the menus)
    src = os.path.join(img, "strategy", "bg.png")
    if os.path.isfile(src):
        w, h, rgba = read_art(src)
        images.append(("hud/strategy/bg.png",) + resample(w, h, rgba, HUD_SCALE) + (None,))
    # the island choice: the sea
    # at half size (640 x 540), the islands' small pictures and outlines at 1.2
    #
    src = os.path.join(img, "strategy", "waterbg.png")
    if os.path.isfile(src):
        w, h, rgba = read_art(src)
        w, h, sea = resample(w, h, rgba, 0.5)
        # the wave tile over it from the screen's top left (its own 15 % alpha;
        # fitted on the island choice act_105875: 1:1 in the 1280 x 720 window,
        # here 0.75). Our screen shows the middle 480 rows of the 540
        tile = os.path.join(img, "strategy", "watertile.png")
        if os.path.isfile(tile):
            tw, th, t = resample(*read_art(tile), 0.75)
            sea, y0 = bytearray(sea), (h - 480) // 2
            for y in range(h):
                for x in range(w):
                    i, j = (y * w + x) * 4, ((y - y0) % th * tw + x % tw) * 4
                    al = t[j + 3]
                    for c in range(3):
                        sea[i + c] = (sea[i + c] * (255 - al) + t[j + c] * al) // 255
            sea = bytes(sea)
        images.append(("hud/strategy/waterbg.png", w, h, sea, None))
    for i in range(5):  # 4: the volcano, from two secured islands on
        for f in ("island1x_%d.png" % i, "island1x_%d_out.png" % i):
            src = os.path.join(img, "strategy", f)
            if os.path.isfile(src):
                w, h, rgba = read_art(src)
                images.append(("hud/strategy/" + f,) + resample(w, h, rgba, 1.2) + (None,))
    # the island map (region choice): each region's piece and its outline at
    # 1.32 (the game's map is about 1.96 times the 1x pieces in a 1280 x 720
    # window: 1.31 on our 480 rows), its place on the island the location
    for piece, (x, y) in region_places(read_config_value("game_path")).items():
        for f in (piece + ".png", piece + "_OL.png"):
            src = os.path.join(img, "strategy", "islands", f)
            if os.path.isfile(src):
                w, h, rgba = read_art(src)
                images.append(("hud/strategy/islands/" + f,) + resample(w, h, rgba, 1.32) +
                              ((round(x * 1.32), round(y * 1.32)),))
    # the corporations' offices: the island reward's strip (the game's 692
    # wide at 0.72: tester 2026-12-02 "everything besides the A continue box
    # bigger"; was 0.6) and the head office screen's picture (at 0.6)
    for f, sc in (("archive", 0.6), ("rust", 0.6), ("pinnacle", 0.6), ("detritus", 0.6),
                  ("archive_small", 0.72), ("rust_small", 0.72), ("pinnacle_small", 0.72), ("detritus_small", 0.72)):
        src = os.path.join(img, "ui", "corps", f + ".png")
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/ui/corps/" + f + ".png",) + resample(w, h, rgba, sc) + (None,))
    for f in ("power_strat.png", "core_strat.png"):
        src = os.path.join(img, "ui", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/ui/" + f,) + resample(w, h, rgba, 1.0) + (None,))
    # the CEOs' portraits for the mission preview and Region Secured (tester
    # 2026-12-01: larger) at 1.4 of the game's 61 px
    d = os.path.join(img, "portraits", "ceo")
    if os.path.isdir(d):
        for f in sorted(os.listdir(d)):
            if re.match(r"^ceo_[a-z]+\.png$", f):
                w, h, rgba = read_art(os.path.join(d, f))
                images.append(("hud/ceo_big/" + f,) + resample(w, h, rgba, 1.4) + (None,))
                # Perfect Island's portrait at 1.8
                images.append(("hud/ceo_xl/" + f,) + resample(w, h, rgba, 1.8) + (None,))
    # the strategy top bar's icons in their own colours, thin outlines and
    # details at 0.8
    for f in ("star_strat.png", "core_strat.png", "power_strat.png", "strategy/people.png"):
        src = os.path.join(img, "ui", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            # reputation, core and power one size up (tester 2026-12-02: "a bit
            # larger to increase clarity"); people stays at 0.8
            sc = 0.8 if "people" in f else 1.05
            images.append(("hud/ui/top/" + os.path.basename(f),) + resample(w, h, rgba, sc) + (None,))
    # the island map's reward icons (the game's 1280 x 720 size on our 480 rows)
    for f in ("star_strat_off.png", "power_strat_off.png", "core_strat_off.png", "pod_strat_off.png"):
        src = os.path.join(img, "ui", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/ui/" + f,) + resample(w, h, rgba, 0.67) + (None,))
    for f in ("star_strat.png", "power_strat.png", "core_strat.png", "pod_strat.png"):  # earned, in their colours
        src = os.path.join(img, "ui", f)
        if os.path.isfile(src):
            images.append(("map/" + f,) + resample(*read_art(src), 0.67) + (None,))
    for f in [n + e for n in ("new_enemies", "new_missions", "new_equip", "new_abilities") for e in ("_off.png", ".png")]:  # Difficulty Setup's rows
        src = os.path.join(img, "advanced", "ui", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("map/" + f,) + resample(w, h, rgba, 0.75) + (None,))
    src = os.path.join(img, "ui", "strategy", "warning.png")  # WARNING: SEISMIC ACTIVITY over the island map (418 of 640 pixels wide in the 360-row video)
    if os.path.isfile(src):
        w, h, rgba = read_art(src)
        images.append(("map/warning.png",) + resample(w, h, rgba, 560 / w) + (None,))
    src = os.path.join(img, "ui", "strategy", "mission_tut.png")  # the page Mission Rewards' region (130 of 640 pixels wide in the 360-row picture)
    if os.path.isfile(src):
        images.append(("map/mission_tut.png",) + resample(*read_art(src), 0.55) + (None,))
    for f in ("text_shadow_left.png", "text_shadow_middle.png", "text_shadow_right.png"):  # the mech tags' haze
        src = os.path.join(img, "ui", "strategy", f)
        if os.path.isfile(src):
            images.append(("hud/ui/strategy/" + f,) + resample(*tinted(*read_art(src), (255, 255, 255)), 0.75) + (None,))
    # the squad screen's victory medals (5-frame strips, 25 x 34 each) at 1.28 (frames 32 wide)
    #
    for f in ("victory_2.png", "victory_3.png", "victory_4.png"):
        src = os.path.join(img, "ui", "hangar", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/ui/hangar/" + f,) + resample(w, h, rgba, 1.28) + (None,))
    # smaller medals for Squad Selection's boxes (0.64: frames 16 wide; tester
    # 2026-12-01: a little larger than the half size)
    for f in ("victory_2.png", "victory_3.png", "victory_4.png"):
        src = os.path.join(img, "ui", "hangar", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hudsmall/ui/hangar/" + f,) + resample(w, h, rgba, 0.64) + (None,))
    # half-size weapon icons for the squad screen (tester 2026-11-29: "the
    # weapon image smaller"; no scaling on the device)
    # (and their subfolders: weapons/passives/, tester 2026-12-09: "Vek
    # Hormones ... didn't have an image")
    for wd in ("weapons/", "advanced/weapons/"):
        for f in weapon_icon_files(img, wd):
            w, h, rgba = read_art(os.path.join(img, wd, f))
            images.append(("hudsmall/" + wd + f,) + resample(w, h, rgba, HUD_SCALE / 2) + (None,))
    # the achievements screen's icons (tester 2026-12-09: "achievements list
    # ... like the base game"; VM pictures stuck_0005/0006: 64 px icons in
    # the game's 1280 window, here 0.6 of that, 38 px: four squad boxes of
    # three across 640); colour and _gray (_Gray in the Advanced Edition's)
    for ad in ("achievements/", "advanced/achievements/"):
        d = os.path.join(img, ad)
        if os.path.isdir(d):
            for f in sorted(os.listdir(d)):
                if f.endswith(".png"):
                    w, h, rgba = read_art(os.path.join(d, f))
                    # two sizes, the
                    # largest that fit the 624 px panel: the Squads page 0.62
                    # (40 px, four boxes of three), Global 0.78 (50 px, two of five)
                    images.append(("hud/ach/" + f.replace("Cataclysm_Gray_2", "Cataclysm_3_Gray").replace("_Gray", "_gray"),) + resample(w, h, rgba, 0.62) + (None,))
                    images.append(("hud/ach_big/" + f.replace("Cataclysm_Gray_2", "Cataclysm_3_Gray").replace("_Gray", "_gray"),) + resample(w, h, rgba, 0.78) + (None,))
    for f in ("coin_on.png", "coin_off.png", "coin_small_on.png", "coin_small_off.png"):
        src = os.path.join(img, "ui", "hangar", f)
        if os.path.isfile(src):
            w, h, rgba = read_art(src)
            images.append(("hud/ui/hangar/" + f,) + resample(w, h, rgba, HUD_SCALE / 2) + (None,))
    for name, out in full_images(img) + [(wd + f, "hud/" + wd + f)
                                          for wd in ("weapons/", "advanced/weapons/")  # the AE's weapon icons too
                                          for f in weapon_icon_files(img, wd)]:
        w, h, rgba = read_art(os.path.join(img, name))
        if is_pilot(out):
            rgba = backed(img, w, h, rgba)
        images.append((out,) + resample(w, h, rgba, HUD_SCALE) + (None,))
    # Perfect Island's cards: the
    # weapon icons at 2.0 (120 x 80) and the pilots' portraits at 1.8 (110)
    for wd in ("weapons/", "advanced/weapons/"):
        d = os.path.join(img, wd)
        if os.path.isdir(d):
            for f in weapon_icon_files(img, wd):  # with the passives' folder (missing before 2026-12-24)
                if f.endswith(".png"):
                    w, h, rgba = read_art(os.path.join(d, f))
                    images.append(("reward/" + wd + f,) + resample(w, h, rgba, 2.0) + (None,))
                    # the shop's larger cards: the game's own size
                    images.append(("shop/" + wd + f,) + resample(w, h, rgba, 1.0) + (None,))
    # the rows' mech icons larger (tester 2026-12-10: "the mechs in the pilot
    # box could be more centered and slightly larger"): 0.9 (hud_images' 0.75: + 20 %)
    for name, out in hud_images(img):
        if out.startswith("hud/") and out.endswith("_ns.png"):
            w, h, rgba = read_art(os.path.join(img, name))
            images.append(("row/" + out[len("hud/"):],) + outlined(*resample(w, h, rgba, HUD_SCALE / 2 * 1.2)) + (None,))
    for name, out in full_images(img):
        if out.startswith("full/portraits/pilots/"):
            w, h, rgba = read_art(os.path.join(img, name))
            images.append(("reward/" + out[len("full/"):],) + resample(w, h, rgba, 1.8) + (None,))
            if re.search(r"/Pilot_[A-Za-z0-9]+\.png$", out):  # Pilot Selection's cards: no cockpit (VM 2026-12-24, a new profile)
                images.append(("hangar/" + out[len("full/"):],) + resample(w, h, rgba, HUD_SCALE) + (None,))
            if re.search(r"/Pilot_[A-Za-z0-9]+\.png$", out):  # "Pilot Found!": 30 px, no cockpit (VM video 2026-12-24)
                images.append(("toast/" + out[len("full/"):],) + resample(w, h, rgba, 0.5) + (None,))
        # the battle's mech rows: a smaller copy (tester 2026-12-09: "the pilot
        # portraits could be slightly smaller"; 0.62, the rows' 0.75 less 17 %)
        if out.startswith(("full/portraits/pilots/", "full/portraits/npcs/")):
            w, h, rgba = read_art(os.path.join(img, name))
            images.append(("row/" + out[len("full/"):],) + row_portrait(img, w, h, rgba) + (None,))

    have = {e[0] for e in images}
    for name, out in alarm_portraits(img):
        w, h, rgba = read_art(os.path.join(img, name))
        images = [e for e in images if e[0] != "row/" + out]  # not the pilot's copy over the calm cockpit
        cut = rgba  # the alarm picture has its cockpit in it: cut out with the calm picture's shape
        calm = os.path.join(img, name.replace("_2.png", ".png"))
        if os.path.isfile(calm):
            cw, ch, crgba = read_art(calm)
            if (cw, ch) == (w, h):
                cut = bytearray(rgba)
                cut[3::4] = crgba[3::4]
                cut = bytes(cut)
        images.append(("row/" + out,) + row_portrait(img, w, h, cut, "back_2.png") + (None,))
        if "full/" + out not in have:
            images.append(("full/" + out,) + resample(w, h, rgba, HUD_SCALE) + (None,))

    # the POD RECOVERED screen (tester 2026-12-03: "still no pod collection
    # screen"; the game's images.lua pod_box layout, VM pictures act_76139
    # and act_76140): our menus show the game's 1:1 layout at POD_SCALE.
    # The door, the inside and the outline go on the base at the game's
    # Location (142, 51) here, so the three line up after the resample.
    pb = os.path.join(img, "ui", "combat", "pod_base.png")
    # the strange pod (unlocks.md): its own base, 5 px higher (its Location
    # (0, -5)), and its own door; the names end with _ftl
    for tail, up in (("", 0), ("_ftl", 5)):
        pf = os.path.join(img, "ui", "combat", "pod_base%s.png" % tail)
        if not os.path.isfile(pf):
            continue
        bw, bh, base = read_art(pf)
        for out_name, part, over_base in (("closed", "pod_door" + tail, True), ("open", "pod_back", True),
                                          ("outline", "pod_door_OL", False)):
            pp = os.path.join(img, "ui", "combat", part + ".png")
            if not os.path.isfile(pp):
                continue
            pw, ph, prgba = read_art(pp)
            canvas = bytearray(base) if over_base else bytearray(bw * bh * 4)
            alpha_over(canvas, bw, bh, prgba, pw, ph, 142, 51 + up)
            images.append(("pod/%s%s.png" % (out_name, tail),) + resample(bw, bh, bytes(canvas), POD_SCALE) + (None,))
    if os.path.isfile(pb):
        for k in range(5):
            sp = os.path.join(img, "ui", "combat", "pod_smoke%d.png" % k)
            if os.path.isfile(sp):
                w, h, rgba = read_art(sp)
                images.append(("pod/smoke%d.png" % k,) + resample(w, h, rgba, POD_SCALE / 2) + (None,))  # this art is at the window's scale (video 2026-12-22: 46 wide at 640)
        for wd in ("weapons/", "weapons/passives/", "advanced/weapons/"):
            d = os.path.join(img, wd)
            if os.path.isdir(d):
                for f in sorted(os.listdir(d)):
                    if f.endswith(".png"):
                        w, h, rgba = read_art(os.path.join(d, f))
                        images.append(("pod/" + wd + f,) + resample(w, h, rgba, POD_SCALE) + (None,))
        for name, out in full_images(img):
            if out.startswith(("full/portraits/pilots/", "full/portraits/npcs/")):
                w, h, rgba = read_art(os.path.join(img, name))
                images.append(("pod/" + out[len("full/"):],) + resample(w, h, rgba, POD_SCALE) + (None,))
    # the enemy turn's backdrop pattern at the board's scale (window art, halved)
    bg = os.path.join(img, "combat", "background_warning.png")
    if os.path.isfile(bg):
        w, h, rgba = read_art(bg)
        images.append(("half/combat/background_warning.png",) + half_size(w, h, rgba) + (None,))
    add_fonts(images, anims, os.path.join(work, FONTS_RELPATH))
    data, rep = write_pack(images, anims)
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, args.out_name or f"island_{args.tiles}.pak")
    with open(out, "wb") as f:
        f.write(data)
    print(f"Wrote {out}: {rep['images']} images ({rep['located']} with a location, "
          f"{rep['alpha4']} with 4-bit alpha), {rep['anims']} animations ({rep['anims_split']} split into frames; "
          f"{rep['anims_without_image']} name an image outside this pack), {rep['bytes'] / 1e6:.1f} MB")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build", help="write <work_path>/pack/island_TILES.pak")
    b.add_argument("--tiles", required=True, help="tile set of the island: " + ", ".join(TILE_SETS))
    b.add_argument("--locations", required=True, help="probe output with LOC lines")
    b.add_argument("--anims", required=True, help="probe output with ANIM lines")
    b.add_argument("--pawns", help="probe output with PAWN lines")
    b.add_argument("--board-scale", default="1", help='the board\'s art larger: "5/4" (tile step 35 x 26); '
                   'default "1" (the game\'s own size, 28 x 21)')
    b.add_argument("--out-name", help="pack file name in <work_path>/pack (default island_TILES.pak)")
    b.add_argument("--work-path", help="work folder (default: config/local.toml)")
    b.add_argument("--game-path", help="game install folder (default: config/local.toml)")
    s = sub.add_parser("synthetic", help="write a test pack with made-up art")
    s.add_argument("out")
    s.add_argument("--mech", action="store_true", help="the pack of tests/data/test_colors.c")
    args = parser.parse_args()
    if args.cmd == "build":
        build(args)
    else:
        data, rep = synthetic_mech() if args.mech else synthetic()
        with open(args.out, "wb") as f:
            f.write(data)
        print(f"Wrote {args.out}: {rep['images']} images, {rep['anims']} animations, {rep['bytes']} bytes")


if __name__ == "__main__":
    main()
