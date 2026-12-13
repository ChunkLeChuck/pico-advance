#!/usr/bin/env python3
"""setup_card.py on a pretend release and card: a new card gets every file; an update replaces
Pico Advance's files and leaves the player's (games, saves, states, labels, BIOS, settings, Wi-Fi,
RetroAchievements, an edited boot.cfg, files of its own) byte for byte; kind(), version() and
check() read a card right. PA_BREAK=boot tests a broken copy (boot.cfg overwritten); it must fail."""
import os, shutil, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import setup_card as sc

if os.environ.get("PA_BREAK") == "boot":
    sc.KEEP_IF_THERE = ()

fails = 0


def ok(cond, what):
    global fails
    if not cond:
        print("!! " + what)
        fails += 1


def put(root, rel, data):
    p = os.path.join(root, *rel.split("/"))
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data)


def read(root, rel):
    with open(os.path.join(root, *rel.split("/")), "rb") as f:
        return f.read()


def release(root, ver):
    put(root, "README.txt", b"Pico Advance: the microSD card, release %s (commit abc1234)\n" % ver.encode())
    put(root, "gammaos/boot.cfg", b"boot=sd\n")
    put(root, "gammaos/current-960x640.pack", b"shelf " + ver.encode() * 1000)
    put(root, "cores/armgba-pico.blob", b"core " + ver.encode())
    put(root, "bios/README.txt", b"bios readme " + ver.encode())
    put(root, "bios/connsys/WIFI_RAM_CODE_soc1_0_2a_1.bin", b"wifi")
    put(root, "licences/slot/COPYING", b"GPL")


T = tempfile.mkdtemp()
try:
    old, new, card = (os.path.join(T, n) for n in ("old", "new", "card"))
    release(old, "1.0.0")
    release(new, "1.1.0")
    os.makedirs(card)

    ok(sc.kind(card) == "empty", "an empty card reads as %s" % sc.kind(card))
    ok(sc.version(new) == "1.1.0", "the release's version reads as %s" % sc.version(new))
    ok(sc.version(card) is None, "an empty card has a version")

    # a new card
    a, r, k = sc.copy(old, card, say=lambda m: None)
    ok((a, r, k) == (len(sc.files(old)), 0, 0), "a new card: %d added, %d replaced, %d kept" % (a, r, k))
    ok(all(read(card, f) == read(old, f) for f in sc.files(old)), "a new card's files differ from the release's")
    ok(os.path.isdir(os.path.join(card, "roms", "gba")), "a new card has no roms/gba")
    ok(sc.kind(card) == "pico" and sc.version(card) == "1.0.0", "the new card reads as %s %s" % (sc.kind(card), sc.version(card)))
    ok(not any(n.endswith(".part") for _, _, fs in os.walk(card) for n in fs), "a .part was left on the card")

    # the player's files, then an update
    mine = {"roms/gba/Game.gba": b"rom", "roms/gba/boxart/Game.ART": b"art", "saves/gba/Game.sav": b"save",
            "states/armgba/Game.ss0": b"state", "bios/gba_bios.bin": b"bios" * 4096,
            "gammaos/settings.bin": b"settings", "gammaos/net/wifi.cfg": b"net", "gammaos/ra/account": b"ra",
            "gammaos/boot.cfg": b"boot=android\n", "notes.txt": b"mine"}
    for f, d in mine.items():
        put(card, f, d)
    a, r, k = sc.copy(new, card, say=lambda m: None)
    ok((a, r, k) == (0, len(sc.files(new)) - 1, 1), "an update: %d added, %d replaced, %d kept" % (a, r, k))
    for f, d in mine.items():
        ok(read(card, f) == d, "the update changed the player's " + f)
    ok(all(read(card, f) == read(new, f) for f in sc.files(new) if f not in sc.KEEP_IF_THERE),
       "the update left an old Pico Advance file")
    ok(sc.version(card) == "1.1.0", "the updated card reads as %s" % sc.version(card))

    # a card with its own GBA folder gets no roms/gba
    card2 = os.path.join(T, "card2")
    put(card2, "roms/gameboyadvance/Game.gba", b"rom")
    ok(sc.kind(card2) == "other", "a card with games reads as %s" % sc.kind(card2))
    sc.copy(new, card2, say=lambda m: None)
    ok(not os.path.exists(os.path.join(card2, "roms", "gba")), "a card with its own GBA folder got roms/gba")

    # a GammaOS Pico card: not Pico Advance; its boot.cfg replaced, its games kept
    card3 = os.path.join(T, "card3")
    put(card3, "README.txt", b"GammaOS Pico\n")
    put(card3, "gammaos/boot.cfg", b"boot=android\n")
    put(card3, "roms/gba/Game.gba", b"rom")
    ok(sc.kind(card3) == "gammaos", "a GammaOS Pico card reads as %s" % sc.kind(card3))
    sc.copy(new, card3, say=lambda m: None)
    ok(read(card3, "gammaos/boot.cfg") == read(new, "gammaos/boot.cfg"), "a GammaOS Pico card kept its boot.cfg")
    ok(read(card3, "roms/gba/Game.gba") == b"rom" and sc.kind(card3) == "pico", "a GammaOS Pico card: games or kind")

    # a GammaOS Pico card whose copy stops midway still reads as GammaOS Pico (README.txt goes last)
    card4 = os.path.join(T, "card4")
    put(card4, "gammaos/boot.cfg", b"boot=android\n")
    real_copyfile, n = sc.shutil.copyfile, [0]

    def failing(a, b):
        n[0] += 1
        real_copyfile(a, b)
        if n[0] == 3:   # the card pulled out after a .part was written
            raise OSError("pulled out")
    sc.shutil.copyfile = failing
    try:
        sc.copy(new, card4, say=lambda m: None)
        ok(False, "a failed copy raised nothing")
    except OSError:
        pass
    sc.shutil.copyfile = real_copyfile
    ok(sc.kind(card4) == "gammaos", "a stopped copy left the card reading as %s" % sc.kind(card4))
    ok(not any(f.endswith(".part") for _, _, fs in os.walk(card4) for f in fs), "a stopped copy left a .part")

    # check(): a folder, the home folder
    p, w = sc.check(card, new)   # (on Windows the temp folder's NTFS is a problem too)
    ok(all("formatted NTFS" in x for x in p) and any("not the top of a drive" in x for x in w),
       "a folder card: %s %s" % (p, w))
    p, w = sc.check(os.path.expanduser("~"), new)
    ok(any("computer's own drive" in x for x in p), "the home folder is not stopped: %s" % p)
    p, w = sc.check(os.path.join(T, "missing"), new)
    ok(p and "not found" in p[0], "a missing card is not stopped: %s" % p)

    # the cards found: Linux's and macOS's mount tables read right; find_cards never raises
    m = sc._mounts_text("/dev/sda2 / ext4 rw 0 0\n/dev/mmcblk0p1 /media/pi/NO\\040NAME vfat rw 0 0\n"
                        "/dev/sdb1 /run/media/u/CARD exfat rw 0 0\n", True)
    ok(m == [("/", "ext4"), ("/media/pi/NO NAME", "vfat"), ("/run/media/u/CARD", "exfat")], "Linux mounts: %s" % m)
    m = sc._mounts_text("/dev/disk3s1s1 on / (apfs, sealed, local, read-only, journaled)\n"
                        "/dev/disk4s1 on /Volumes/NO NAME (msdos, local, nodev, nosuid, noowners)\n", False)
    ok(m == [("/", "apfs"), ("/Volumes/NO NAME", "msdos")], "macOS mounts: %s" % m)
    ok(isinstance(sc.find_cards(), list), "find_cards gave no list")
finally:
    shutil.rmtree(T, ignore_errors=True)

print("setup_card: %s" % ("FAILED (%d)" % fails if fails else "pass"))
sys.exit(1 if fails else 0)
