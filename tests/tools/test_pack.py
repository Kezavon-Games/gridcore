#!/usr/bin/env python3
"""Unit tests for tools/convert/pack.py with made-up art and probe lines (no game data)."""

import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools", "convert"))
import pack  # noqa: E402


class ProbeLines(unittest.TestCase):
    def test_locations(self):
        locs = pack.parse_locations(["LOC a/b.png -28 1", "locations 1", "LOC bad", "files 3"])
        self.assertEqual(locs, {"a/b.png": (-28, 1)})
        with self.assertRaises(ValueError):
            pack.parse_locations(["LOC a.png 0.5 1"])

    def test_anims(self):
        a = pack.parse_anims(["ANIM Walk u/w.png -14.5 3 4 -1 0.055 1", "ANIM X u/x.png 0 0 -1 3 -1 -1",
                              "anims 2"])
        self.assertEqual(a["Walk"], {"image": "u/w.png", "x2": -29, "y2": 6, "frames": 4, "height": -1,
                                     "time_ms": 55, "loop": 1})
        self.assertEqual(a["X"]["frames"], 0)
        self.assertEqual(a["X"]["height"], 3)
        self.assertEqual(a["X"]["time_ms"], 0xFFFF)
        self.assertEqual(a["X"]["loop"], 0xFF)
        with self.assertRaises(ValueError):
            pack.parse_anims(["ANIM W u.png 0.25 0 1 -1 1 1"])


class Pawns(unittest.TestCase):
    def test_pawn_entries(self):
        pawns = pack.parse_pawns(["PAWN Hornet2 hornet 1", "PAWN Rock rock1 0", "PAWN Lost nothing 0", "pawns 3"])
        self.assertEqual(pawns["Hornet2"], ("hornet", 1))
        anims = {"hornet": {"image": "h.png", "row": 0}, "horneta": {"image": "ha.png"}, "rock1": {"image": "r.png"},
                 "hornetd": {"image": "hd.png"}, "rock1_broken": {"image": "rb.png"}, "rock1w_broken": {"image": "rw.png"}, "hornetw": {"image": "hw.png"}}
        self.assertEqual(pack.add_pawns(anims, pawns), 2)
        self.assertEqual(anims["pawn:Hornet2"], {"image": "ha.png", "row": 1})   # the idle strip
        self.assertEqual(anims["pawn:Rock"], {"image": "r.png", "row": 0})
        self.assertNotIn("pawn:Lost", anims)
        self.assertEqual(anims["pawn_death:Hornet2"], {"image": "hd.png", "row": 1})   # Image + "d"
        self.assertEqual(anims["pawn_broken:Rock"], {"image": "rb.png", "row": 0})   # Image + "_broken"
        self.assertEqual(anims["pawn_wbroken:Rock"], {"image": "rw.png", "row": 0})   # Image + "w_broken"
        self.assertNotIn("pawn_death:Rock", anims)
        self.assertEqual(anims["pawn_water:Hornet2"], {"image": "hw.png", "row": 1})   # Image + "w"


class Writer(unittest.TestCase):
    def test_layout(self):
        data, rep = pack.synthetic()
        magic, ver, n_img, n_anim, img_off, anim_off, str_off, str_size = pack.HEADER.unpack_from(data)
        self.assertEqual((magic, ver, n_img, n_anim), (b"GCPK", 1, 13, 18))
        self.assertEqual(rep["anims_without_image"], 1)
        strings = data[str_off:str_off + str_size]

        def name(off):
            return strings[off:strings.index(b"\0", off)].decode()
        imgs = [pack.IMAGE.unpack_from(data, img_off + 32 * i) for i in range(n_img)]
        self.assertEqual([name(e[0]) for e in imgs],
                         ["combat/fire_forest_strip4.png", "combat/fire_strip4.png", "combat/firefront_strip4.png",
                          "combat/structures/str_test1_broken.png", "combat/structures/str_test1_on.png",
                          "combat/tiles_grass/acid_0.png", "combat/tiles_test/building_sheet.png",
                          "combat/tiles_test/ground_0.png", "combat/tiles_test/mountain_explode.png", "effects/acid_pool0.png", "effects/test/boom.png",
                          "units/test/walker.png", "zz_test/on_the_face.png"])
        for e in imgs:
            self.assertEqual(e[7] % 4, 0)
            self.assertEqual(e[8] % 4, 0)
            stride = (e[1] + 1) // 2 if e[5] & pack.FLAG_ALPHA4 else (e[1] + 7) // 8
            self.assertLessEqual(e[8] + stride * e[2], len(data))
        self.assertEqual(imgs[7][3:6], (-28, 1, pack.FLAG_LOCATION))
        self.assertEqual(imgs[9][3:6], (-1, 0, pack.FLAG_LOCATION | pack.FLAG_ALPHA4))   # partly transparent
        self.assertEqual(data[imgs[9][8]:imgs[9][8] + 4], bytes([0x88, 0x80, 0x88, 0x80]))  # alpha 0x80 >> 4
        self.assertEqual(rep["alpha4"], 1)
        anims = [pack.ANIM.unpack_from(data, anim_off + 32 * i) for i in range(n_anim)]
        self.assertEqual([name(e[0]) for e in anims], ["Boom", "FireBack", "FireForest", "FireFront", "Hold_1", "Hold_1_Emerge", "Hold_Break", "Hold_Off", "IceBlock_Death", "IceBlock_Emerge",
                                                    "Shield_Emerge", "SmokeBack", "Walker", "Water",
                                                        "loc:building_1_0", "loc:building_2_0",
                                                        "loc:building_2_1", "pawn:TestWalker2"])
        self.assertEqual(anims[16][1:4], (6, 4, -2))           # the sheet, offset (2, -1) in half pixels
        self.assertEqual(anims[17][1:6], (11, -15, 4, 3, 2))
        self.assertEqual(anims[17][9], 1)                     # row
        self.assertEqual(anims[12][1:6], (11, -15, 4, 3, 2))   # image, x2, y2, frames, frame width
        self.assertEqual(anims[0][5], 4)                     # 9 pixels for 2 frames: the floor (mech_laser_a.png 173 for 4)

    def test_alpha4_choice(self):
        opaque = bytes([1, 2, 3, 255, 0, 0, 0, 0] * 5)
        self.assertFalse(pack.wants_alpha4(10, 1, opaque))             # 0 / 255 only: 1-bit mask
        soft = bytearray(opaque)
        soft[3] = 200                                                    # 1 of 5 visible pixels partly transparent
        self.assertTrue(pack.wants_alpha4(10, 1, bytes(soft)))
        px, mask = pack.to_rgb565_and_alpha4(3, 1, bytes([0, 0, 0, 255, 0, 0, 0, 0x7F, 0, 0, 0, 0x10]))
        self.assertEqual(mask, bytes([0xF7, 0x10]))

    def test_rgb565_and_mask(self):
        px, mask = pack.to_rgb565_and_mask(9, 1, bytes([255, 255, 255, 128] + [8, 4, 8, 127] * 8))
        self.assertEqual(struct.unpack("<9H", px)[:2], (0xFFFF, (1 << 11) | (1 << 5) | 1))
        self.assertEqual(mask, bytes([0x80, 0x00]))

    def test_pick_images(self):
        with tempfile.TemporaryDirectory() as d:
            for p in ["combat/tiles_grass/g.png", "combat/tiles_sand/s.png", "combat/icons/i.png",
                      "units/u.png", "effects/e.png", "ui/x.png", "advanced/a.png", "units/notes.txt"]:
                os.makedirs(os.path.join(d, os.path.dirname(p)), exist_ok=True)
                open(os.path.join(d, p), "wb").close()
            self.assertEqual(pack.pick_images(d, "grass"),
                             ["combat/icons/i.png", "combat/tiles_grass/g.png", "effects/e.png", "units/u.png"])
            # another island: its own tile set, plus the grass files it does not have
            self.assertEqual(pack.pick_images(d, "sand"),
                             ["combat/icons/i.png", "combat/tiles_grass/g.png", "combat/tiles_sand/s.png",
                              "effects/e.png", "units/u.png"])
            with self.assertRaises(ValueError):
                pack.pick_images(d, "moon")


class FakeFont:
    """A made-up font (no game data): 'A' is a 4 x 6 pixel block on a
    16-unit grid at size 16 (1 unit = 1 px), other characters are empty."""
    upem, ascent, descent = 16, 12, -4

    def __init__(self):
        self.cmap = {ord("A"): 1}

    def advance(self, g):
        return 6 if g == 1 else 3

    def contours(self, g):
        if g != 1:
            return []
        return [[(1, 0, 1), (1, 6, 1), (5, 6, 1), (5, 0, 1)]]


class Interface(unittest.TestCase):
    def test_half_size_takes_the_odd_pixels(self):
        w, h = 4, 2
        rgba = bytearray(w * h * 4)
        rgba[(1 * w + 1) * 4:(1 * w + 1) * 4 + 4] = b"\x10\x20\x30\xff"
        rgba[(1 * w + 3) * 4:(1 * w + 3) * 4 + 4] = b"\x40\x50\x60\xff"
        hw, hh, out = pack.half_size(w, h, bytes(rgba))
        self.assertEqual((hw, hh), (2, 1))
        self.assertEqual(out, b"\x10\x20\x30\xff\x40\x50\x60\xff")

    def test_resample(self):
        # 2 x 2: one opaque red pixel, one opaque blue, two clear; half size
        # averages the colour of the opaque ones, alpha by coverage
        rgba = bytes((255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 0, 0, 0, 0, 0, 0))
        w, h, out = pack.resample(2, 2, rgba, 0.5)
        self.assertEqual((w, h), (1, 1))
        self.assertEqual(out[0], 127)
        self.assertEqual(out[2], 127)
        self.assertEqual(out[3], 127)  # half covered
        w, h, out = pack.resample(2, 2, rgba, 1.5)
        self.assertEqual((w, h), (3, 3))
        self.assertEqual(out[:4], bytes((255, 0, 0, 255)))  # the corner keeps its pixel

    def test_font_strip(self):
        w, h, rgba, cw, asc = pack.font_image(FakeFont(), 16, (0.5, 0.5), -1)
        n = pack.FONT_LAST - pack.FONT_FIRST + 1
        self.assertEqual(w, n * cw)
        self.assertEqual(asc, 12)
        a = ord("A") - pack.FONT_FIRST
        self.assertEqual(rgba[(a * cw) * 4] >> 3, 5)  # advance 6, tracking -1
        self.assertEqual(rgba[0] >> 3, 2)            # the space: 3 - 1
        self.assertEqual(rgba[(a * cw) * 4 + 3], 0)  # row 0 is not drawn
        ink = [(x, y) for y in range(1, h) for x in range(cw) if rgba[((y * w) + a * cw + x) * 4 + 3]]
        # the block: x 1 to 4, from 6 units above the baseline to it (rows 6 to 11 below the ascent line)
        self.assertEqual(min(ink), (1, 7))
        self.assertEqual(len(ink), 4 * 6)


class ShellTurns(unittest.TestCase):
    def test_quarter_turn_points_right(self):
        # 2 x 4, the nose (red) in the top row: a quarter turn clockwise puts it in the right column
        rgba = bytes((255, 0, 0, 255)) * 2 + bytes((0, 0, 255, 255)) * 6
        w, h, out = pack.rotate(2, 4, rgba, 90)
        self.assertEqual((w, h), (4, 2))
        self.assertEqual(out[(0 * 4 + 3) * 4:(0 * 4 + 3) * 4 + 4], bytes((255, 0, 0, 255)))
        self.assertEqual(out[(1 * 4 + 0) * 4:(1 * 4 + 0) * 4 + 4], bytes((0, 0, 255, 255)))

    def test_half_turn_and_names(self):
        rgba = bytes((255, 0, 0, 255)) * 2 + bytes((0, 0, 255, 255)) * 6
        w, h, out = pack.rotate(2, 4, rgba, 180)
        self.assertEqual((w, h), (2, 4))
        self.assertEqual(out[(3 * 2) * 4:(3 * 2) * 4 + 4], bytes((255, 0, 0, 255)))  # the nose at the bottom
        turns = pack.shell_turns("effects/shotup_x.png", 2, 4, rgba)
        self.assertEqual([t[0] for t in turns][:2], ["effects/shotup_x.png@1", "effects/shotup_x.png@2"])
        self.assertEqual(len(turns), pack.SHELL_TURNS - 1)
        self.assertEqual(pack.shell_turns("effects/explo_x.png", 2, 4, rgba), [])
        # an emitter's image (emitters.lua) is turned too
        self.assertEqual(len(pack.shell_turns("effects/smoke/s.png", 2, 4, rgba, {"effects/smoke/s.png"})),
                         pack.SHELL_TURNS - 1)

    def test_emitter_images(self):
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, "scripts"))
            with open(os.path.join(d, "scripts", "emitters.lua"), "w") as f:
                f.write('E = {\n\timage = "effects/smoke/a.png",\n}\nF = E:new{ image = "combat/b.png" }\n')
            self.assertEqual(pack.emitter_images(d), {"effects/smoke/a.png", "combat/b.png"})
            self.assertEqual(pack.emitter_images(None), set())


class BoardScaleTest(unittest.TestCase):
    """pack.py --board-scale: the larger board."""

    def test_steps(self):
        self.assertEqual(pack.board_steps("1"), (28, 21))
        self.assertEqual(pack.board_steps("5/4"), (35, 26))
        with self.assertRaises(ValueError):
            pack.board_steps("3")

    def test_scale_cells_keeps_frames(self):
        # 2 frames of 3 x 2 pixels, 2 rows: each frame a single colour
        w, h = 6, 4
        px = bytearray()
        for y in range(h):
            for x in range(w):
                px += bytes((x // 3 * 100 + 50, y // 2 * 100 + 50, 0, 255))
        nw, nh, out = pack.scale_cells(w, h, bytes(px), 2, 2, 35 / 28, 26 / 21)
        self.assertEqual((nw, nh), (2 * 4, 2 * 2))  # round(3 * 1.25) = 4, round(2 * 1.238) = 2
        for y in range(nh):
            for x in range(nw):
                k = (y * nw + x) * 4
                self.assertEqual((out[k], out[k + 1]), (x // 4 * 100 + 50, y // 2 * 100 + 50))

    def test_scale_cells_sharp(self):
        # nearest pixel: no new colours
        w, h = 4, 4
        px = bytes([255, 0, 0, 255] * 8 + [0, 0, 255, 255] * 8)
        nw, nh, out = pack.scale_cells(w, h, px, 1, 1, 1.25, 1.25)
        self.assertEqual((nw, nh), (5, 5))
        colours = {out[i:i + 4] for i in range(0, len(out), 4)}
        self.assertEqual(colours, {bytes([255, 0, 0, 255]), bytes([0, 0, 255, 255])})

    def test_cells_and_rounding(self):
        anims = {"a": {"image": "x.png", "frames": 4, "height": 3}, "b": {"image": "x.png", "frames": 0, "height": -1}}
        self.assertEqual(pack.image_cells(anims), {"x.png": (4, 3)})
        self.assertEqual([pack.scale_round(v, 1.25) for v in (-28, -15, 1, 0, 30)], [-35, -19, 1, 0, 38])


class BlastTest(unittest.TestCase):
    def test_the_lower_right_quarter(self):
        # 5 x 5, the same on both sides: the quarter starts at column 3 (between
        # two columns), row 2 (the middle row)
        w, h = 5, 5
        px = b"".join(bytes([x * 10, y * 10, 0, 255]) for y in range(h) for x in range(w))
        nw, nh, out = pack.blast_quarter(w, h, px, 2)
        self.assertEqual((nw, nh), (4, 6))
        self.assertEqual(out[:4], bytes([30, 20, 0, 255]))
        self.assertEqual(out[-4:], bytes([40, 40, 0, 255]))
        nw, nh, _ = pack.blast_quarter(w, h, px, 1000)
        self.assertEqual((nw, nh), (pack.BLAST_W, pack.BLAST_H))


class AdvancedImagesTest(unittest.TestCase):
    def test_the_file_under_advanced(self):
        with tempfile.TemporaryDirectory() as d:
            for p in ("effects/a.png", "advanced/effects/a.png", "advanced/effects/b.png"):
                os.makedirs(os.path.dirname(os.path.join(d, p)), exist_ok=True)
                open(os.path.join(d, p), "w").close()
            anims = {k: {"image": "effects/%s.png" % k} for k in "abc"}
            self.assertEqual(pack.advanced_images(anims, d), 1)
            self.assertEqual([anims[k]["image"] for k in "abc"], ["effects/a.png", "advanced/effects/b.png", "effects/c.png"])


class OwnTileSetTest(unittest.TestCase):
    def test_grass_names_take_the_islands_picture(self):
        anims = {"Water": {"image": "combat/tiles_grass/water_anim.png"}, "Fall": {"image": "combat/tiles_grass/waterfall_D.png"}}
        names = {"combat/tiles_acid/water_anim.png", "combat/tiles_grass/waterfall_D.png"}
        self.assertEqual(pack.own_tile_set(anims, names, "acid"), 1)
        self.assertEqual(anims["Water"]["image"], "combat/tiles_acid/water_anim.png")
        self.assertEqual(anims["Fall"]["image"], "combat/tiles_grass/waterfall_D.png")
        self.assertEqual(pack.own_tile_set(anims, names, "grass"), 0)


if __name__ == "__main__":
    unittest.main()
