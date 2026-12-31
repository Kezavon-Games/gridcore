#!/usr/bin/env python3
"""The glyph files of the game's languages for the device: pack/lang/NAME.glf.

latin.glf: the letters over ASCII of the 11 languages in the common text files
and the names of all 17 languages (the page Select language); the others hold
every character that the language's texts use, from the game's bitmap fonts
(subfont.py), and for Russian the texts' letters from Roboto, as the game's
fonts.lua takes it. Made from the user's own install; never in the repository.

Usage: python3 tools/convert/langfont.py GAME_DIR WORK_DIR OUT_DIR
"""
import csv
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pack  # noqa: E402
import subfont  # noqa: E402
import ttf  # noqa: E402

FILES = ("Global", "New", "Objectives", "Pawns", "Pilots", "Weapons", "Tooltips", "Missions", "Population", "Achievements")
FOLDERS = {"chinese": ("zhs", "zh-Hans", "black"), "chinese_traditional": ("zht", "zh-Hant", "black"), "japanese": ("ja", "jp", "NotoSans"),
           "korean": ("ko", "ko", "NotoSans"), "thai": ("th", "th", "NotoSerif"), "arabic": ("ar", "ar", "NotoSans")}
# the size of the game's bitmap fonts for each of our fonts: the capitals as high as ours
SIZES = {"label": "8", "toast": "10", "button": "17", "banner": "19", "medium": "13", "name": "10", "small": "Small", "smallb": "Small",
         "text": "8", "textb": "8", "textl": "10", "textlb": "10"}
NAMES = "简体中文 繁體中文 Français Deutsch Italiano Polski Português (Brasil) Русский Español (España) (Latino) 日本語 한국어 Svenska ไทย Türkçe العربيه"
AR_FORMS = "".join(chr(c) for c in range(0xFE70, 0xFEFD))
BOLD = {"smallb", "textb", "textlb"}


def texts(game, folder=None):
    out = []
    for n in FILES:
        p = os.path.join(game, "scripts", "localization", folder or "", n + ".csv")
        if os.path.isfile(p):
            with open(p, encoding="utf-8-sig", newline="") as f:
                out += [c for r in csv.reader(f) for c in r[1:]]
    return "".join(out)


def own_words():
    """the characters of our own words (present/pr_words.c)"""
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "present", "pr_words.c"), encoding="utf-8") as f:
        return {c for c in f.read() if ord(c) > 126}


def alpha4(rows, w):
    out = bytearray()
    for r in rows:
        v = [(x * 15 + 127) // 255 for x in r] + [0] * (w - len(r) + 1)
        out += bytes(v[i] << 4 | v[i + 1] for i in range(0, w, 2))
    return bytes(out)


def outline(font, ch, size, phase, tracking, ss):
    """a glyph of an outline font: advance, x, y over the baseline, w, h, bits"""
    if ord(ch) not in font.cmap:
        return None
    adv, rows = ttf.glyph(font, ch, size, phase, ss)
    asc = round(font.ascent * size / font.upem)
    rows = [[round(v * 255) for v in r] for r in rows]
    ink = [y for y, r in enumerate(rows) if any(r)]
    adv = max(0, adv + tracking)
    if not ink:
        return adv, 0, 0, 0, 0, b""
    rows = rows[ink[0]:ink[-1] + 1]
    w = max(x + 1 for r in rows for x, v in enumerate(r) if v)
    return adv, 0, ink[0] - asc, w, len(rows), alpha4([r[:w] for r in rows], w)


def bitmap(font, ch, bold):
    g = font.glyph(ord(ch))
    if not g:
        return None
    adv, x, rise, rows = g
    ink = [y for y, r in enumerate(rows) if any(r)]
    if not ink:
        return round(adv), 0, 0, 0, 0, b""
    rows = [list(r) for r in rows[ink[0]:ink[-1] + 1]]
    if bold:  # the game's files have one weight: a second stroke one pixel to the right, half as strong
        rows = [[max(v, r[i - 1] // 2 if i else 0) for i, v in enumerate(r + [0])] for r in rows]
    w = len(rows[0])
    return round(adv), round(x), ink[0] - rise, w, len(rows), alpha4(rows, w)


def write(path, fonts):
    head, table, bits = bytearray(), bytearray(), bytearray()
    base = 8 + 16 * len(fonts)
    total = sum(len(g) for g in fonts.values()) * 16
    seen = {}
    for key, glyphs in fonts.items():
        head += struct.pack("<8sII", key.encode(), base + len(table), len(glyphs))
        for code in sorted(glyphs):
            adv, x, y, w, h, b = glyphs[code]
            if not (-128 <= x < 128 and -128 <= y < 128 and adv < 128):
                raise ValueError('glyph %x of %s: %s' % (code, key, (adv, x, y, w, h)))
            if b not in seen:
                seen[b] = base + total + len(bits)
                bits += b
            table += struct.pack("<IIbbbBB3x", code, seen[b], adv, x, y, w, h)
    with open(path, "wb") as f:
        f.write(b"GLF1" + struct.pack("<I", len(fonts)) + head + table + bits)
    return base + len(table) + len(bits)


def main(argv):
    game, work, out = argv
    fdir = os.path.join(work, pack.FONTS_RELPATH)
    os.makedirs(out, exist_ok=True)

    def ttf_font(n):
        with open(os.path.join(fdir, n), "rb") as f:
            return ttf.Font(f.read())

    def sub(d, stem, size):
        with open(os.path.join(fdir, d, "%s_%s.font" % (stem, size)), "rb") as f:
            return subfont.SubFont(f.read())

    outlines = {n: ttf_font(n) for n in {f[1] for f in pack.FONTS} | {"Roboto-Regular.ttf", "Roboto-Bold.ttf"}}
    ours = own_words()
    latin = {c for c in texts(game) + NAMES if ord(c) > 126} | {c for c in ours if ord(c) < 0x600}
    subs = {}
    names = {}  # a character of a language's name -> the glyph from that language's font
    for folder, (_, d, stem) in FOLDERS.items():
        for key in SIZES:
            subs[folder, key] = sub(d, stem, SIZES[key])
    fonts = {}
    for key, fname, size, phase, tracking, ss in pack.FONTS:
        g = fonts[key] = {}
        roboto = "Roboto-Bold.ttf" if "Bold" in fname else "Roboto-Regular.ttf"
        for c in latin:
            r = outline(outlines[fname], c, size, phase, tracking, ss)
            if not r and "Nunito" in fname:
                r = outline(outlines[roboto], c, size, phase, tracking, ss)
            if r:
                g[ord(c)] = r
        for folder in FOLDERS:
            for c in NAMES + (AR_FORMS if folder == "arabic" else ""):
                if ord(c) > 0x5FF and ord(c) not in g and not (folder == "arabic" and ord(c) < 0xFE70):
                    r = bitmap(subs[folder, key], c, key in BOLD)
                    if r:
                        g[ord(c)] = r
    print("latin", write(os.path.join(out, "latin.glf"), fonts))
    # Russian: the text fonts whole from Roboto (fonts.lua, Extended_FontStyles)
    chars = {c for c in latin if ord(c) < 0x2E80} | set(map(chr, range(32, 127)))
    fonts = {}
    for key, fname, size, phase, tracking, ss in pack.FONTS:
        if "Nunito" in fname:
            f = outlines["Roboto-Bold.ttf" if "Bold" in fname else "Roboto-Regular.ttf"]
            fonts[key] = {ord(c): r for c in chars for r in [outline(f, c, size, phase, tracking, ss)] if r}
    print("ru", write(os.path.join(out, "ru.glf"), fonts))
    for folder, (name, _, _) in FOLDERS.items():
        chars = set(texts(game, folder)) | ours | set(map(chr, range(32, 127))) | set(AR_FORMS if folder == "arabic" else "")
        fonts, none = {}, set()
        for key in SIZES:
            fonts[key] = {}
            for c in chars:
                r = bitmap(subs[folder, key], c, key in BOLD) if c >= " " else None
                if r:
                    fonts[key][ord(c)] = r
                elif c >= " ":
                    none.add(c)
        print(name, write(os.path.join(out, name + ".glf"), fonts), "without a glyph:", "".join(sorted(none))[:40])


if __name__ == "__main__":
    main(sys.argv[1:])
