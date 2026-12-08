#!/usr/bin/env python3
"""The cart shelf's labels (documentation/pure-advance-shelf.md): one .ART per GBA game, made on the PC.

    make_labels.py <games folder or SD card> <download cache dir> [--base "<game name>=<CRC32>"]... [--force]

slot's art server (art.slot-cfw.fyi, the index slot itself reads) keeps a scan of each cart's label,
found by the ROM's CRC32, so a game's file name does not matter. A patched ROM (a fan translation)
has a CRC of its own: --base gives the CRC of the cart it was made from. Each scan is fitted as slot
fits it (it covers the label, centred, over black), dithered to RGB565 and written beside the games,
to <folder>/boxart/<game name>.ART, 352 x 181, named as the console names the game: a .gba file by
its name, a .zip with one ROM by the zip's name, a .zip with several by each ROM's name. A .7z is
listed as without a label (its CRCs are not read here). Given an SD card (or any folder holding
roms/gba, gba or gameboyadvance), its GBA folders are worked. Labels already there are kept unless
--force. The downloads stay in the cache dir; the index is fetched again each run (the cached one
when the server does not answer). Pillow only: labels_app.py is this with a window.
"""
import argparse, io, json, os, struct, sys, urllib.request, zipfile, zlib
from PIL import Image

ART_BASE = "https://art.slot-cfw.fyi/"
MAGIC = b"GART"     # the .ART header (tools/ayaneo/gba/gen_boxart.py, emu/gba/gba_boxart.c)
LW, LH = 352, 181   # the label on a full-size cart (pa_shelf.h's fractions of 480 x 283)
BAYER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
SYSTEM_DIRS = ("gba", "gameboyadvance")   # the console's GBA folders (emu/gba/sd_fat.c k_systems)
NOT_ROOTS = ("gammaos", "saves", "states", "cores", "bios", "boxart", "gba_states",   # (not_a_rom_root)
             "system volume information", "lost.dir")


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": "pico-advance-labels"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def is_image(data):
    try:
        Image.open(io.BytesIO(data)).verify()
        return True
    except Exception:
        return False


def cached(cache, name, urls, ok, fresh=False):
    """the first of urls whose answer passes ok, kept in the cache as name (the cached copy first,
    unless fresh; then the cached copy when none answers); None when there is none"""
    path = os.path.join(cache, name)
    old = open(path, "rb").read() if os.path.exists(path) else None
    if old is not None and not fresh and ok(old):
        return old
    for u in urls:
        try:
            data = get(u)
        except Exception:
            continue
        if not ok(data):
            continue
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
        return data
    return old if old is not None and ok(old) else None


def is_index(data):
    try:
        return isinstance(json.loads(data), dict)
    except Exception:
        return False


def label(scan):
    """the scan fitted to the label, an ordered dither ahead of the 565 cut (no bands), as .ART"""
    im = Image.open(io.BytesIO(scan)).convert("RGBA")
    flat = Image.new("RGBA", im.size, (0, 0, 0, 255))
    flat.alpha_composite(im)
    k = max(LW / im.width, LH / im.height)
    w, h = max(LW, round(im.width * k)), max(LH, round(im.height * k))
    im = flat.convert("RGB").resize((w, h), Image.LANCZOS)
    x, y = (w - LW) // 2, (h - LH) // 2
    px = im.crop((x, y, x + LW, y + LH)).tobytes()
    out = bytearray(LW * LH * 2)
    i = o = 0
    for y in range(LH):
        row = BAYER[y & 3]
        for x in range(LW):
            t = row[x & 3]   # red and blue + t/2, green + t/4 (their 8 and 4 levels a step), cut down
            r, g, b = px[i] + (t >> 1), px[i + 1] + (t >> 2), px[i + 2] + (t >> 1)
            v = ((min(r, 255) & 0xF8) << 8) | ((min(g, 255) & 0xFC) << 3) | (min(b, 255) >> 3)
            out[o] = v & 0xFF
            out[o + 1] = v >> 8
            i += 3
            o += 2
    return struct.pack("<4sHHHH", MAGIC, 1, 0, LW, LH) + bytes(out)


def subdirs(path, names=None):
    """path's folders (those named one of names, without case)"""
    try:
        found = sorted(os.listdir(path))
    except OSError:
        return []
    return [os.path.join(path, d) for d in found
            if (names is None or d.lower() in names) and os.path.isdir(os.path.join(path, d))]


def game_folders(path):
    """the GBA folders of an SD card (or of any folder holding them), where the console looks
    (sd_fat.c gba_sd_list_roms): roms/<system>, <system>, and <folder>/<system> and
    <folder>/roms/<system> for each other folder (ES-DE's ROMs, EmuDeck's Emulation/roms);
    else the folder itself"""
    roots = subdirs(path, ("roms",)) + [path]
    for top in subdirs(path):
        name = os.path.basename(top).lower()
        if name != "roms" and name not in SYSTEM_DIRS and name not in NOT_ROOTS and not name.startswith("."):
            roots += [top] + subdirs(top, ("roms",))
    out, seen = [], set()
    for r in roots:
        for p in subdirs(r, SYSTEM_DIRS):
            k = os.path.normcase(os.path.realpath(p))
            if k not in seen:
                seen.add(k)
                out.append(p)
    return out or [path]


def cut(name, ext):
    return name[:-len(ext)] if name.lower().endswith(ext) else name


def zip_name(m):
    """an entry's name as the console reads it (rom_archive.c zip_name_utf8): UTF-8 when its flag
    says so or its bytes read as UTF-8 (macOS sets no flag), else code page 437"""
    if m.flag_bits & 0x800:
        return m.filename
    try:
        return m.filename.encode("cp437").decode("utf-8")
    except UnicodeError:
        return m.filename


def games(folder):
    """(name, crc) for each game in folder, named as the console names it; crc is a function giving
    the CRC32 as 8 hex digits, or a string saying why there is none"""
    for fn in sorted(os.listdir(folder)):
        p = os.path.join(folder, fn)
        low = fn.lower()
        if fn.startswith(".") or not os.path.isfile(p):
            continue
        if low.endswith(".gba"):
            yield fn[:-4], (lambda p=p: "%08X" % zlib.crc32(open(p, "rb").read()))
        elif low.endswith(".7z"):
            yield cut(fn[:-3], ".gba"), "a .7z: zip it or unpack it to get its label"
        elif low.endswith(".zip"):
            try:
                with zipfile.ZipFile(p) as z:
                    roms = [m for m in z.infolist() if not m.is_dir() and m.filename.lower().endswith(".gba")]
            except Exception:   # broken, or a name that is not what its flag says
                yield cut(fn[:-4], ".gba"), "the .zip cannot be read"
                continue
            if len(roms) == 1:
                yield cut(fn[:-4], ".gba"), (lambda c=roms[0].CRC: "%08X" % c)
            for m in roms if len(roms) > 1 else ():
                yield cut(zip_name(m).replace("\\", "/").rsplit("/", 1)[-1], ".gba"), (lambda c=m.CRC: "%08X" % c)


def run(folders, cache, force=False, base=None, say=print):
    """labels for the games in folders; say gets each line to show. (made, kept, missed)"""
    base = base or {}
    os.makedirs(cache, exist_ok=True)
    say("Reading the label list from slot's art server...")
    index = cached(cache, "index.json", [ART_BASE + "index.json"], is_index, fresh=True)
    if index is None:
        say("No connection to the art server, and no saved copy of its list. Check the internet connection.")
        return 0, 0, []
    index = json.loads(index)
    made, kept, missed = 0, 0, []
    for folder in folders:
        found = list(games(folder))
        say("%s: %d games" % (os.path.normpath(folder), len(found)))
        for name, crc in found:
            out = os.path.join(folder, "boxart", name + ".ART")
            if os.path.exists(out) and not force:
                kept += 1
                continue
            if isinstance(crc, str):
                missed.append("%s: %s" % (name, crc))
                continue
            crc = base.get(name) or crc()
            entry = index.get(crc)
            path = entry.get("support-texture") if isinstance(entry, dict) else None
            if not isinstance(path, str) or not path.startswith("GBA/") or not path.endswith(".png"):
                missed.append("%s: no label scan for CRC %s (a patched or rare game?)" % (name, crc))
                continue
            scan = cached(cache, crc + ".scan", [ART_BASE + path[:-4] + ".webp", ART_BASE + path], is_image)
            if not scan:
                missed.append("%s: the download failed, try again later" % name)
                continue
            try:
                art = label(scan)
            except Exception as e:
                missed.append("%s: %s" % (name, e))
                continue
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out + ".part", "wb") as f:
                f.write(art)
            os.replace(out + ".part", out)
            made += 1
            say("Label made: " + name)
    say("Labels: %d made, %d kept, %d without" % (made, kept, len(missed)))
    for m in missed:
        say("   " + m)
    return made, kept, missed


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("roms")
    ap.add_argument("cache")
    ap.add_argument("--base", action="append", default=[])
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    base = {}
    for b in a.base:   # "<game name>=<crc>", the name with or without .gba
        name, crc = b.rsplit("=", 1)
        base[cut(name, ".gba")] = "%08X" % int(crc, 16)
    run(game_folders(a.roms), a.cache, a.force, base)


if __name__ == "__main__":
    main()
