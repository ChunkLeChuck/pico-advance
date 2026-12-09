#!/usr/bin/env python3
"""make_labels.py offline (test_pa.sh 8): label() gives the bytes of the numpy method it replaced
(the scan fitted, Bayer dither, the 565 cut) on images of many shapes and modes; games() names each
game as the console does (sd_fat.c: a .gba by its name, a .zip with one ROM by the zip's, a .zip with
several by each ROM's, "Game.gba.zip" as "Game") with the CRC of the ROM inside; copy_games() puts
games on a card (a .rar unpacked, the BIOS to bios/) as the console then reads them. A .7z and a
.rar need a bsdtar (Linux: libarchive-tools). PA_BREAK=1 tests a broken copy (no dither, one name
wrong), PA_BREAK=copy one broken only in the copy (CRCs of a .rar and a .7z, the BIOS), PA_BREAK=shell
the labels' cart shells one off, PA_BREAK=patched slot's hacks and translations not read, PA_BREAK=serial the game codes' list not
read; each must fail."""
import io, json, os, random, shutil, struct, subprocess, sys, tempfile, types, zipfile, zlib
import numpy as np
from PIL import Image

sys.stdout.reconfigure(errors="backslashreplace")   # the names below on a console of another code page
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_labels as ml

if os.environ.get("PA_BREAK") == "copy":   # the copy only: a .rar's and a .7z's CRCs wrong, no BIOS found
    ml.hexcrc = lambda data: (lambda: "00000000")
    ml.bios = lambda p: None
elif os.environ.get("PA_BREAK") == "patched":   # slot's named entries not read
    ml.patched_crcs = lambda index: {}
elif os.environ.get("PA_BREAK") == "serial":     # libretro's list read as empty
    ml.serial_crcs = lambda text: {}
elif os.environ.get("PA_BREAK") == "shell":   # the labels' shells one off
    ml.cart_shells = types.SimpleNamespace(**vars(ml.cart_shells))
    ml.cart_shells.shell_of = lambda code, real=ml.cart_shells.shell_of: real(code) + 1
elif os.environ.get("PA_BREAK"):
    ml.BAYER = ((0, 0, 0, 0),) * 4
    real_cut = ml.cut
    ml.cut = lambda name, ext: name if name == "Game.gba" else real_cut(name, ext)


def label_numpy(scan):   # the method of the numpy version (git log -S to_565)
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

# copy_games: the games of a folder (searched through, not its boxart) on a new card, a .rar unpacked,
# the BIOS to bios/; the card then read as the console reads it gives the same names and CRCs
with tempfile.TemporaryDirectory() as d:
    src, card = os.path.join(d, "src"), os.path.join(d, "card")
    for p in ("sub", "boxart", "seven"):
        os.makedirs(os.path.join(src, p))
    open(os.path.join(src, "Plain.gba"), "wb").write(b"plain")
    open(os.path.join(src, "sub", "Deep.gba"), "wb").write(b"deep")
    open(os.path.join(src, "boxart", "Skip.gba"), "wb").write(b"skip")
    open(os.path.join(src, "readme.txt"), "wb").write(b"r")
    with zipfile.ZipFile(os.path.join(src, "Game.gba.zip"), "w") as z:
        z.writestr("in/x.gba", b"one")
    # made by WinRAR (RAR5): Solo x.gba "one"; Duo Duo1.gba "d1", sub/Duo2.gba "d2"; Uni ポケモン.gba "u1",
    # Ελληνικά.gba "u2" (here under a name outside Windows' code page: its tar.exe could not open it)
    data = os.path.join(os.path.dirname(os.path.abspath(__file__)), "test_data")
    try:
        ml.unpack(os.path.join(data, "Uni.rar"))
        uni = 1
    except OSError as e:   # must read elsewhere; Windows' own tar.exe (libarchive 3.8.9) crashes on these names
        uni = 0 if os.name == "nt" else 1
        print("note: Uni.rar: %s%s" % (e, ", left out of the test" if not uni else ""))
    for r, n in (("Solo.rar", "Solo.rar"), ("Duo.rar", "Duo.rar"), ("Uni.rar", "Двойной.rar"))[:2 + uni]:
        shutil.copyfile(os.path.join(data, r), os.path.join(src, n))
    with zipfile.ZipFile(os.path.join(src, "Nes.zip"), "w") as z:   # no GBA game: not copied
        z.writestr("game.nes", b"nes")
    open(os.path.join(src, "Empty.gba"), "wb").close()               # the console skips it: not copied
    open(os.path.join(src, "Bad.zip"), "wb").write(b"PK no zip")     # unreadable: not copied, said why
    os.makedirs(os.path.join(card, "roms", "gba"))
    open(os.path.join(card, "roms", "gba", "Plain.gba"), "wb").write(b"PLAIN")   # another game, the same size: kept
    open(os.path.join(src, "seven", "x.gba"), "wb").write(b"seven")
    made7z = False
    for t in ([os.path.join(os.environ.get("SystemRoot", "C:\\Windows"), "System32", "tar.exe")] if os.name == "nt" else []) + ["bsdtar", "tar"]:
        try:
            subprocess.run([t, "-a", "-cf", os.path.join(src, "Packed.7z"), "-C", os.path.join(src, "seven"), "x.gba"],
                           capture_output=True)
        except OSError:
            continue
        if open(os.path.join(src, "Packed.7z"), "rb").read(6) == b"7z\xbc\xaf\x27\x1c":
            made7z = True
            break
    shutil.rmtree(os.path.join(src, "seven"))
    if not made7z:
        print("!! no bsdtar to make a .7z (Linux: libarchive-tools)")
        ok = False
    fake_bios = bytes(rnd.getrandbits(8) for _ in range(ml.BIOS_SIZE))
    ml.BIOS_CRC = zlib.crc32(fake_bios)
    open(os.path.join(src, "gba_bios.bin"), "wb").write(fake_bios)
    said = []
    jobs = ml.copy_games([src], card, say=said.append)
    c = lambda b: "%08X" % zlib.crc32(b)
    want = {"Plain": c(b"PLAIN"), "Deep": c(b"deep"), "Game": c(b"one"), "Solo": c(b"one"),
            "Duo1": c(b"d1"), "Duo2": c(b"d2"), "Packed": c(b"seven")}
    if uni:
        want.update({"ポケモン": c(b"u1"), "Ελληνικά": c(b"u2")})
    gba = os.path.join(card, "roms", "gba")
    got = {n: (x if isinstance(x, str) else x()) for f, found in jobs for n, x in found}
    if [f for f, _ in jobs] != [gba] or got != want:
        print("!! copy_games: %s %s" % ([f for f, _ in jobs], got))
        ok = False
    for m in ("Not copied, the card has another game named Plain.gba", "Not copied, no GBA game inside: Nes.zip",
              "Not copied, the .zip cannot be read: Bad.zip",
              "Games: %d copied, 0 already on the card" % (6 + 2 * uni)):
        if m not in said:
            print("!! copy_games did not say: %s (%s)" % (m, said))
            ok = False
    files = sorted(os.listdir(gba))
    if files != sorted(["Plain.gba", "Deep.gba", "Game.gba.zip", "Solo.gba", "Duo1.gba", "Duo2.gba", "Packed.7z"] +
                       ["ポケモン.gba", "Ελληνικά.gba"][:2 * uni]) or open(os.path.join(gba, "Plain.gba"), "rb").read() != b"PLAIN":
        print("!! the card's games: %s" % files)
        ok = False
    here = {n: (x if isinstance(x, str) else x()) for f, found in ml.jobs_here([card]) for n, x in found}
    if here != want:
        print("!! the card read again: %s" % here)
        ok = False
    bios_out = os.path.join(card, "bios", "gba_bios.bin")
    if not os.path.exists(bios_out) or open(bios_out, "rb").read() != fake_bios:
        print("!! the BIOS is not in bios/gba_bios.bin")
        ok = False
    said = []
    ml.copy_games([src], card, say=said.append)
    if "Games: 0 copied, %d already on the card" % (6 + 2 * uni) not in said:
        print("!! copied again: %s" % said)
        ok = False
    os.makedirs(os.path.join(card, "gba"))   # a second GBA folder: dropping the card copies nothing between them
    open(os.path.join(card, "gba", "Other.gba"), "wb").write(b"other")
    said = []
    jobs = ml.copy_games([card], card, say=said.append)   # the card itself dropped: its labels only
    got = {n: (x if isinstance(x, str) else x()) for f, found in jobs for n, x in found}
    if said or got != dict(want, Other=c(b"other")) or os.path.exists(os.path.join(gba, "Other.gba")):
        print("!! the card dropped on itself: %s %s" % (said, got))
        ok = False
    card2 = os.path.join(d, "card2")   # its GBA folder chosen as the card
    os.makedirs(os.path.join(card2, "roms", "gba"))
    ml.copy_games([os.path.join(src, "Plain.gba"), os.path.join(src, "gba_bios.bin")],
                  os.path.join(card2, "roms", "gba"), say=lambda m: None)
    if not os.path.exists(os.path.join(card2, "roms", "gba", "Plain.gba")) or \
       not os.path.exists(os.path.join(card2, "bios", "gba_bios.bin")):
        print("!! a GBA folder as the card: %s" % [os.path.relpath(os.path.join(r, f), card2) for r, _, fs in os.walk(card2) for f in fs])
        ok = False
    jobs = ml.jobs_here([os.path.join(src, "Duo.rar"), os.path.join(src, "Plain.gba")])
    if [(f, [n for n, _ in found]) for f, found in jobs] != [(src, ["Duo", "Plain"])] or not isinstance(jobs[0][1][0][1], str):
        print("!! a .rar and a .gba dropped, no card: %s" % jobs)
        ok = False

# the cart shells: a code's own entry, then its first three letters, then its first letter, else 0
import cart_shells as cs
for code, want in (("AXVE", 1), ("AXPJ", 2), ("BPEE", 3), ("BPRE", 4), ("BPGP", 5), ("U32J", 6), ("V49E", 7),
                   ("KYGE", 8), ("KYGJ", 0), ("RZWE", 9), ("RZWJ", 10), ("MPAE", 11), ("BPRX", 4), ("ABCD", 0),
                   ("", 0), ("AXV", 0), ("A\x00VE", 0)):
    if cs.shell_of(code) != want:
        print("!! shell_of(%r) = %d, not %d" % (code, cs.shell_of(code), want))
        ok = False
if len(cs.SHELLS) <= max(list(cs.CODES.values()) + list(cs.FIRST.values())):
    print("!! a code names a shell past SHELLS")
    ok = False
if len(cs.SHELLS) > 16:   # emu/gba/pico_current.c PA_SHELLS
    print("!! more shells than the shelf loads")
    ok = False

# the game code read from a .gba and from a .zip. A kept label gets its game's shell after its pixels,
# its pixels as they were; one of a game without a code, or one that cannot be read now, stays as it
# is. A made label has its shell. A second run changes nothing.
with tempfile.TemporaryDirectory() as d:
    head = bytes(0xAC) + b"AXVE" + bytes(0x100)
    emer = bytes(0xAC) + b"BPEE" + bytes(0x100)
    gba = os.path.join(d, "roms", "gba")
    os.makedirs(os.path.join(gba, "boxart"))
    open(os.path.join(gba, "Ruby.gba"), "wb").write(head)
    with zipfile.ZipFile(os.path.join(gba, "Fire.zip"), "w") as z:
        z.writestr("Fire.gba", bytes(0xAC) + b"BPRE" + bytes(0x100))
    open(os.path.join(gba, "Tiny.gba"), "wb").write(b"tiny")
    open(os.path.join(gba, "Gone.zip"), "wb").write(b"not a zip")
    open(os.path.join(gba, "Emer.gba"), "wb").write(emer)
    codes = {n: r.code() for n, r in ml.games(gba) if not isinstance(r, str)}
    if codes != {"Ruby": "AXVE", "Fire": "BPRE", "Tiny": "", "Emer": "BPEE"}:
        print("!! game codes: %s" % codes)
        ok = False
    px = bytes(rnd.getrandbits(8) for _ in range(4 * 3 * 2))
    old = struct.pack("<4sHHHH", b"GART", 1, 0, 4, 3) + px
    for n in ("Ruby", "Fire", "Tiny"):
        open(os.path.join(gba, "boxart", n + ".ART"), "wb").write(old)
    open(os.path.join(gba, "boxart", "Gone.ART"), "wb").write(old + cs.label_trailer(3))
    buf = io.BytesIO()
    Image.new("RGB", (60, 40), (200, 30, 30)).save(buf, "PNG")
    scan = buf.getvalue()
    index = json.dumps({"%08X" % zlib.crc32(emer): {"support-texture": "GBA/Emer.png"}}).encode()
    real_cached = ml.cached
    ml.cached = lambda cache, name, *a, **k: index if name == "index.json" else scan   # no network
    try:
        for run_no, tally in ((1, "Labels: 1 made, 4 kept, 0 without"), (2, "Labels: 0 made, 5 kept, 0 without")):
            said = []
            ml.run(ml.jobs_here([d]), os.path.join(d, "cache"), say=said.append)
            arts = {n: open(os.path.join(gba, "boxart", n + ".ART"), "rb").read()
                    for n in ("Ruby", "Fire", "Tiny", "Gone", "Emer")}
            want = {"Ruby": old + cs.label_trailer(1), "Fire": old + cs.label_trailer(4), "Tiny": old,
                    "Gone": old + cs.label_trailer(3), "Emer": ml.label(scan) + cs.label_trailer(3)}
            if arts != want or tally not in said:
                print("!! kept labels, run %d: %s %s" % (run_no, {n: a[-8:] for n, a in arts.items()}, said))
                ok = False
    finally:
        ml.cached = real_cached
    if cs.shell_in(old) is not None or cs.shell_in(old + cs.label_trailer(9)) != 9 or \
       cs.with_shell(old + cs.label_trailer(9), 2) != old + cs.label_trailer(2):
        print("!! shell_in / with_shell")
        ok = False

# a fan translation: not under its own CRC in slot's list, but in a named entry's "crcs"
with tempfile.TemporaryDirectory() as d:
    gba = os.path.join(d, "roms", "gba")
    os.makedirs(gba)
    mom = bytes(0xAC) + b"A3UJ" + bytes(0x100)
    open(os.path.join(gba, "Mom.gba"), "wb").write(mom)
    buf = io.BytesIO()
    Image.new("RGB", (60, 40), (30, 30, 200)).save(buf, "PNG")
    scan = buf.getvalue()
    index = json.dumps({"mother-3-english": {"crcs": ["00000000", "%08X" % zlib.crc32(mom)], "name": "Mother 3",
                                             "support-texture": "GBA/support-texture/mother-3-english.png"}}).encode()
    real_cached = ml.cached
    ml.cached = lambda cache, name, *a, **k: index if name == "index.json" else scan   # no network
    try:
        said = []
        ml.run(ml.jobs_here([d]), os.path.join(d, "cache"), say=said.append)
        out = os.path.join(gba, "boxart", "Mom.ART")
        if not os.path.exists(out) or open(out, "rb").read() != ml.label(scan) + cs.label_trailer(0):
            print("!! a translation in slot's named entries got no label: %s" % said)
            ok = False
    finally:
        ml.cached = real_cached

# a fan translation slot does not list: the label of the cart with its game code (libretro's list),
# or with the same game's code of another region (a translation that made ASBJ into ASBE); a game
# whose code has no cart there gets none
with tempfile.TemporaryDirectory() as d:
    gba = os.path.join(d, "roms", "gba")
    os.makedirs(gba)
    open(os.path.join(gba, "Saiban.gba"), "wb").write(bytes(0xAC) + b"ASBJ" + bytes(0x100) + b"patched")
    open(os.path.join(gba, "SaibanE.gba"), "wb").write(bytes(0xAC) + b"ASBE" + bytes(0x100) + b"patched E")
    open(os.path.join(gba, "Other.gba"), "wb").write(bytes(0xAC) + b"ZZZJ" + bytes(0x100))
    buf = io.BytesIO()
    Image.new("RGB", (60, 40), (30, 200, 30)).save(buf, "PNG")
    scan = buf.getvalue()
    index = json.dumps({"A0F4801F": {"support-texture": "GBA/support-texture/A0F4801F.png"}}).encode()
    serials = (b'clrmamepro (\n\tname "Nintendo - Game Boy Advance"\n)\n\n'
               b'game (\n\tcomment "Gyakuten Saiban (Japan)"\n\tserial "AGB-ASBJ-JPN"\n\trom (\n\t\tcrc C88F0952\n\t)\n)\n\n'
               b'game (\n\tcomment "Gyakuten Saiban (Japan) (Rev 1)"\n\tserial "AGB-P-ASBJ"\n\trom (\n\t\tcrc a0f4801f\n\t)\n)\n')
    asked = []
    real_cached = ml.cached

    def fake(cache, name, *a, **k):   # no network
        asked.append(name)
        return index if name == "index.json" else serials if name == "gba-serial.dat" else scan
    ml.cached = fake
    try:
        said = []
        ml.run(ml.jobs_here([d]), os.path.join(d, "cache"), say=said.append)
        outs = [os.path.join(gba, "boxart", n + ".ART") for n in ("Saiban", "SaibanE")]
        if not all(os.path.exists(o) and open(o, "rb").read() == ml.label(scan) + cs.label_trailer(0) for o in outs) or \
           os.path.exists(os.path.join(gba, "boxart", "Other.ART")) or "A0F4801F.scan" not in asked or \
           asked.count("gba-serial.dat") != 1 or "Labels: 2 made, 0 kept, 1 without" not in said:
            print("!! a translation by its game code: %s %s" % (asked, said))
            ok = False
    finally:
        ml.cached = real_cached

# the list's other serial forms: no region, and a board name after the code
forms = ml.serial_crcs('serial "AGB-BDYP"\n\trom (\n\t\tcrc 0000000a\n\t)\n'
                       'serial "AGB-P-BR4J (RK3xx-J1)"\n\trom (\n\t\tcrc 0000000B\n\t)\n')
if forms != {"BDYP": ["0000000A"], "BR4J": ["0000000B"]}:
    print("!! serial forms: %s" % forms)
    ok = False

print("labels: ok" if ok else "labels: FAILED")
sys.exit(0 if ok else 1)
