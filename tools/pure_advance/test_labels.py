#!/usr/bin/env python3
"""make_labels.py offline (test_pa.sh 8): label() gives the bytes of the numpy method it replaced
(the scan fitted, Bayer dither, the 565 cut) on images of many shapes and modes; games() names each
game as the console does (sd_fat.c: a .gba by its name, a .zip with one ROM by the zip's, a .zip with
several by each ROM's, "Game.gba.zip" as "Game") with the CRC of the ROM inside. PA_BREAK=1 tests a
broken copy (no dither, one name wrong), which must fail."""
import io, os, random, struct, sys, tempfile, zipfile, zlib
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_labels as ml

if os.environ.get("PA_BREAK"):
    ml.BAYER = ((0, 0, 0, 0),) * 4
    real_cut = ml.cut
    ml.cut = lambda name, ext: name if name == "Game.gba" else real_cut(name, ext)


def label_numpy(scan):   # the method of the numpy version (git log -S to_565 tools/pure_advance)
    LW, LH = ml.LW, ml.LH
    im = Image.open(io.BytesIO(scan)).convert("RGBA")
    flat = Image.new("RGBA", im.size, (0, 0, 0, 255))
    flat.alpha_composite(im)
    k = max(LW / im.width, LH / im.height)
    w, h = max(LW, round(im.width * k)), max(LH, round(im.height * k))
    im = flat.convert("RGB").resize((w, h), Image.LANCZOS)
    x, y = (w - LW) // 2, (h - LH) // 2
    a = np.asarray(im.crop((x, y, x + LW, y + LH))).astype(np.float64)
    t = np.tile(np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0,
                (LH // 4 + 1, LW // 4 + 1))[:LH, :LW]
    for ch, step in ((0, 8), (1, 4), (2, 8)):
        a[:, :, ch] = np.minimum(a[:, :, ch] + t * step, 255)
    v = a.astype(np.uint8).astype(np.uint16)
    v = ((v[:, :, 0] & 0xF8) << 8) | ((v[:, :, 1] & 0xFC) << 3) | (v[:, :, 2] >> 3)
    return struct.pack("<4sHHHH", b"GART", 1, 0, LW, LH) + v.astype("<u2").tobytes()


ok = True
rnd = random.Random(7)
for w, h in ((352, 181), (640, 480), (100, 300), (1000, 200), (7, 5)):
    for mode in ("RGB", "RGBA", "P", "L"):
        im = Image.frombytes("RGBA", (w, h), bytes(rnd.getrandbits(8) for _ in range(w * h * 4))).convert(mode)
        b = io.BytesIO()
        im.save(b, "PNG")
        if ml.label(b.getvalue()) != label_numpy(b.getvalue()):
            print("!! label differs: %dx%d %s" % (w, h, mode))
            ok = False
for col in ((255, 255, 255), (0, 0, 0), (250, 253, 249)):
    b = io.BytesIO()
    Image.new("RGB", (352, 181), col).save(b, "PNG")
    if ml.label(b.getvalue()) != label_numpy(b.getvalue()):
        print("!! label differs: plain %s" % (col,))
        ok = False

with tempfile.TemporaryDirectory() as d:
    open(os.path.join(d, "Plain.gba"), "wb").write(b"plain")
    with zipfile.ZipFile(os.path.join(d, "Game.gba.zip"), "w") as z:
        z.writestr("in/x.gba", b"one")
    with zipfile.ZipFile(os.path.join(d, "Pair.zip"), "w") as z:
        z.writestr("A.gba", b"a")
        z.writestr("sub/B.GBA", b"b")
        z.writestr("notes.txt", b"n")
    class RawName(zipfile.ZipInfo):   # the name's bytes as given, no UTF-8 flag (as macOS writes)
        __slots__ = ()

        def _encodeFilenameFlags(self):
            return self.filename.encode("cp437"), self.flag_bits & ~0x800
    with zipfile.ZipFile(os.path.join(d, "Mac.zip"), "w") as z:
        for n, data in (("Pokémon.gba", b"p"), ("Two.gba", b"t")):
            z.writestr(RawName(n.encode("utf-8").decode("cp437")), data)
    with zipfile.ZipFile(os.path.join(d, "Mac.zip")) as z:
        if any(m.flag_bits & 0x800 for m in z.infolist()):
            print("!! the test's macOS zip has the UTF-8 flag")
            ok = False
    open(os.path.join(d, "Packed.7z"), "wb").write(b"7z")
    open(os.path.join(d, "readme.txt"), "wb").write(b"r")
    got = {n: (c if isinstance(c, str) else c()) for n, c in ml.games(d)}
    want = {"A": "%08X" % zlib.crc32(b"a"), "B": "%08X" % zlib.crc32(b"b"), "Game": "%08X" % zlib.crc32(b"one"),
            "Pokémon": "%08X" % zlib.crc32(b"p"), "Two": "%08X" % zlib.crc32(b"t"),
            "Packed": got.get("Packed"), "Plain": "%08X" % zlib.crc32(b"plain")}
    if got != want or not isinstance(got.get("Packed"), str):
        print("!! games() names or CRCs: %s" % got)
        ok = False
    for p in ("roms/gba", "Emulation/roms/GBA", "Games/GameBoyAdvance", "saves/gba/x"):   # (saves: not a place for games)
        os.makedirs(os.path.join(d, *p.split("/")))
    want = [os.path.join(d, *p.split("/")) for p in ("roms/gba", "Emulation/roms/GBA", "Games/GameBoyAdvance")]
    if ml.game_folders(d) != want:
        print("!! game_folders: %s" % ml.game_folders(d))
        ok = False
    if ml.game_folders(os.path.join(d, "roms", "gba")) != [os.path.join(d, "roms", "gba")]:
        print("!! game_folders on a games folder: %s" % ml.game_folders(os.path.join(d, "roms", "gba")))
        ok = False

print("labels: ok" if ok else "labels: FAILED")
sys.exit(0 if ok else 1)
