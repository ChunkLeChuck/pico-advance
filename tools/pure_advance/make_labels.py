#!/usr/bin/env python3
"""The cart shelf's labels (documentation/pure-advance-shelf.md): one .ART per GBA ROM, made on the PC.

    make_labels.py <roms/gba dir> <download cache dir> [--base "<rom name>=<CRC32>"]... [--force]

slot's art server (art.slot-cfw.fyi, the index slot itself reads) keeps a scan of each cart's label,
found by the ROM's CRC32. A patched ROM (a fan translation) has a CRC of its own: --base gives the
CRC of the cart it was made from. Each scan is fitted as slot fits it (it covers the label, centred,
over black), dithered to RGB565 and written to <roms/gba dir>/boxart/<rom name>.ART, 352 x 181.
Labels already there are kept unless --force. The downloads stay in the cache dir; the index is
fetched again each run (the cached one when the server does not answer).
"""
import argparse, io, json, os, struct, sys, urllib.request, zlib
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "ayaneo", "gba"))
from gen_boxart import MAGIC, to_565   # noqa: E402

ART_BASE = "https://art.slot-cfw.fyi/"
LW, LH = 352, 181   # the label on a full-size cart (pa_shelf.h's fractions of 480 x 283)
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": "pure-advance-labels"})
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
    im = Image.open(io.BytesIO(scan)).convert("RGBA")
    flat = Image.new("RGBA", im.size, (0, 0, 0, 255))
    flat.alpha_composite(im)
    k = max(LW / im.width, LH / im.height)
    w, h = max(LW, round(im.width * k)), max(LH, round(im.height * k))
    im = flat.convert("RGB").resize((w, h), Image.LANCZOS)
    x, y = (w - LW) // 2, (h - LH) // 2
    a = np.asarray(im.crop((x, y, x + LW, y + LH))).astype(np.float64)
    t = np.tile(BAYER, (LH // 4 + 1, LW // 4 + 1))[:LH, :LW]
    for ch, step in ((0, 8), (1, 4), (2, 8)):   # ordered dither ahead of the 565 cut: no bands
        a[:, :, ch] = np.minimum(a[:, :, ch] + t * step, 255)
    w, h, data = to_565(Image.fromarray(a.astype(np.uint8), "RGB"))
    return struct.pack("<4sHHHH", MAGIC, 1, 0, w, h) + data


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("roms")
    ap.add_argument("cache")
    ap.add_argument("--base", action="append", default=[])
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    base = {}
    for b in a.base:   # "<rom name>=<crc>", the name with or without .gba
        name, crc = b.rsplit("=", 1)
        if name.lower().endswith(".gba"):
            name = name[:-4]
        base[name] = "%08X" % int(crc, 16)
    os.makedirs(a.cache, exist_ok=True)
    os.makedirs(os.path.join(a.roms, "boxart"), exist_ok=True)
    index = cached(a.cache, "index.json", [ART_BASE + "index.json"], is_index, fresh=True)
    if index is None:
        sys.exit("no art index: %sindex.json did not answer and none is cached" % ART_BASE)
    index = json.loads(index)
    made, kept, missed = 0, 0, []
    for fn in sorted(os.listdir(a.roms)):
        stem, ext = os.path.splitext(fn)
        if ext.lower() != ".gba":
            continue
        out = os.path.join(a.roms, "boxart", stem + ".ART")
        if os.path.exists(out) and not a.force:
            kept += 1
            continue
        crc = base.get(stem) or "%08X" % zlib.crc32(open(os.path.join(a.roms, fn), "rb").read())
        entry = index.get(crc)
        path = entry.get("support-texture") if isinstance(entry, dict) else None
        if not isinstance(path, str) or not path.startswith("GBA/") or not path.endswith(".png"):
            missed.append("%s (%s: no label scan)" % (stem, crc))
            continue
        scan = cached(a.cache, crc + ".scan", [ART_BASE + path[:-4] + ".webp", ART_BASE + path], is_image)
        if not scan:
            missed.append("%s (%s: download failed)" % (stem, crc))
            continue
        try:
            art = label(scan)
        except Exception as e:
            missed.append("%s (%s: %s)" % (stem, crc, e))
            continue
        with open(out + ".part", "wb") as f:
            f.write(art)
        os.replace(out + ".part", out)
        made += 1
    print("labels: %d made, %d kept, %d without" % (made, kept, len(missed)))
    for m in missed:
        print("   " + m)


if __name__ == "__main__":
    main()
