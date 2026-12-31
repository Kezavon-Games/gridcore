#!/usr/bin/env python3
"""Spike 0.1: read resources/resource.dat from the user's game install.

Assumed layout, all integers little-endian uint32:
    count
    offset[count]                 0 = empty slot
    at each offset: data_size, name_len, name (name_len bytes), data (data_size bytes)

Commands:
    list     check every entry and print a summary (names, sizes, image sizes).
             Prints no file contents.
    extract  write every entry to <work_path>/extracted/resource/ and fully
             check every PNG. The output folder must be outside the repository.

Usage:
    python3 tools/convert/resdat.py list
    python3 tools/convert/resdat.py extract
"""

import argparse
import collections
import os
import re
import struct
import sys
import zlib

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CONFIG_PATH = os.environ.get("GRIDCORE_CONFIG") or os.path.join(REPO_ROOT, "config", "local.toml")  # another one: make_pack.py
DAT_RELPATH = os.path.join("resources", "resource.dat")
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"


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


def read_entries(dat):
    """Yield (slot, name, data_offset, data_size). Raise ValueError on a bad entry."""
    file_size = os.fstat(dat.fileno()).st_size
    (count,) = struct.unpack("<I", dat.read(4))
    if 4 + 4 * count > file_size:
        raise ValueError(f"index count {count} does not fit in the file")
    offsets = struct.unpack(f"<{count}I", dat.read(4 * count))
    for slot, offset in enumerate(offsets):
        if offset == 0:
            continue
        if offset + 8 > file_size:
            raise ValueError(f"slot {slot}: offset {offset} is past the end of the file")
        dat.seek(offset)
        data_size, name_len = struct.unpack("<II", dat.read(8))
        data_offset = offset + 8 + name_len
        if data_offset + data_size > file_size:
            raise ValueError(f"slot {slot}: entry is past the end of the file")
        name = dat.read(name_len).decode("utf-8")
        yield slot, name, data_offset, data_size


def png_size(dat, data_offset, data_size):
    """Return (width, height) from the PNG header, or None if the entry is not a PNG."""
    if data_size < 24:
        return None
    dat.seek(data_offset)
    head = dat.read(24)
    if head[:8] != PNG_SIGNATURE or head[12:16] != b"IHDR":
        return None
    return struct.unpack(">II", head[16:24])


def png_check(data):
    """Return None if the PNG is complete and valid (chunk CRCs and image data), else a reason."""
    if data[:8] != PNG_SIGNATURE:
        return "bad signature"
    pos, idat, seen_end = 8, [], False
    while pos + 12 <= len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        ctype = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        if len(body) != length or pos + 12 + length > len(data):
            return "truncated chunk"
        (crc,) = struct.unpack(">I", data[pos + 8 + length:pos + 12 + length])
        if zlib.crc32(ctype + body) != crc:
            return f"bad CRC in {ctype!r}"
        if ctype == b"IDAT":
            idat.append(body)
        pos += 12 + length
        if ctype == b"IEND":
            seen_end = True
            break
    if not seen_end:
        return "no IEND chunk"
    try:
        zlib.decompress(b"".join(idat))
    except zlib.error as e:
        return f"image data does not decompress: {e}"
    return None


def human(n):
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.1f} {unit}" if unit != "B" else f"{n} B"
        n /= 1024


def cmd_list(dat):
    by_ext = collections.defaultdict(lambda: [0, 0])
    by_folder = collections.defaultdict(lambda: [0, 0])
    sizes_by_folder = collections.defaultdict(collections.Counter)
    bad_png = []
    total = entries = 0

    for _, name, data_offset, data_size in read_entries(dat):
        entries += 1
        total += data_size
        ext = os.path.splitext(name)[1].lower() or "<none>"
        by_ext[ext][0] += 1
        by_ext[ext][1] += data_size
        parts = name.split("/")
        folder = "/".join(parts[:2]) if len(parts) > 2 else parts[0] if len(parts) > 1 else "<root>"
        by_folder[folder][0] += 1
        by_folder[folder][1] += data_size
        if ext == ".png":
            wh = png_size(dat, data_offset, data_size)
            if wh is None:
                bad_png.append(name)
            else:
                sizes_by_folder[folder][wh] += 1

    print("# resource.dat inventory")
    print(f"Entries: {entries}   Data size: {human(total)}")
    print(f"PNG entries with a bad header: {len(bad_png)}")
    for name in bad_png[:20]:
        print(f"  {name}")

    print("\n## By extension")
    for ext, (count, size) in sorted(by_ext.items(), key=lambda kv: -kv[1][1]):
        print(f"{ext:<10} {count:>6} {human(size):>10}")

    print("\n## By folder (first two levels): count, size, most common PNG sizes (w x h)")
    for folder, (count, size) in sorted(by_folder.items()):
        common = ", ".join(f"{w}x{h} ({n})" for (w, h), n in sizes_by_folder[folder].most_common(4))
        print(f"{folder:<36} {count:>5} {human(size):>10}  {common}")


def cmd_extract(dat, out_dir):
    written = 0
    png_ok = 0
    png_bad = []
    for _, name, data_offset, data_size in read_entries(dat):
        target = os.path.normpath(os.path.join(out_dir, name))
        if not target.startswith(out_dir + os.sep):
            sys.exit(f"Unsafe entry name, stopping: {name!r}")
        os.makedirs(os.path.dirname(target), exist_ok=True)
        dat.seek(data_offset)
        data = dat.read(data_size)
        with open(target, "wb") as f:
            f.write(data)
        written += 1
        if name.lower().endswith(".png"):
            reason = png_check(data)
            if reason is None:
                png_ok += 1
            else:
                png_bad.append((name, reason))
    print(f"Extracted {written} files to the work path.")
    print(f"PNG files fully decoded: {png_ok} valid, {len(png_bad)} invalid.")
    for name, reason in png_bad[:20]:
        print(f"  {name}: {reason}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("command", choices=["list", "extract"])
    parser.add_argument("--game-path", help="game install folder (default: config/local.toml)")
    parser.add_argument("--work-path", help="output folder (default: config/local.toml)")
    args = parser.parse_args()

    game_path = args.game_path or read_config_value("game_path")
    if not game_path:
        sys.exit("No game path. Set game_path in config/local.toml or pass --game-path.")
    dat_path = os.path.join(game_path, DAT_RELPATH)
    if not os.path.isfile(dat_path):
        sys.exit(f"Cannot find {DAT_RELPATH} in the game folder.")

    with open(dat_path, "rb") as dat:
        try:
            if args.command == "list":
                cmd_list(dat)
            else:
                work_path = args.work_path or read_config_value("work_path")
                if not work_path:
                    sys.exit("No work path. Set work_path in config/local.toml or pass --work-path.")
                out_dir = os.path.abspath(os.path.join(work_path, "extracted", "resource"))
                if out_dir == REPO_ROOT or out_dir.startswith(REPO_ROOT + os.sep):
                    sys.exit("The work path is inside the repository. Choose a folder outside it.")
                cmd_extract(dat, out_dir)
        except (ValueError, UnicodeDecodeError, struct.error) as e:
            sys.exit(f"resource.dat does not match the expected format: {e}")


if __name__ == "__main__":
    main()
