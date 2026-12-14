#!/usr/bin/env python3
"""The cart shelf's labels (documentation/pico-advance-shelf.md): one .ART per GBA game, made on the PC.

    make_labels.py <games folder, game or SD card> <download cache dir> [--copy-to <SD card>]
                   [--base "<game name>=<CRC32>"]... [--force]

slot's art server (art.slot-cfw.fyi, the index slot itself reads) keeps a scan of each cart's label,
found by the ROM's CRC32, so a game's file name does not matter. A patched ROM (a fan translation)
has a CRC of its own: slot lists some by theirs; the others get the label of the cart with their
game code (SERIALS_URL); --base gives the CRC of the cart it was made from. Each scan is fitted as slot
fits it (it covers the label, centred, over black), dithered to RGB565 and written beside the games,
to <folder>/boxart/<game name>.ART, 352 x 181, named as the console names the game: a .gba file by
its name, a .zip or .7z with one ROM by the archive's name, one with several by each ROM's name.
Given an SD card (or any folder holding roms/gba, gba or gameboyadvance), its GBA folders are worked.
--copy-to copies the games first (a folder's are searched through) to the card's GBA folder (roms/gba
when it has none), a .rar unpacked (the console reads .gba, .zip and .7z), and a GBA BIOS found among
them to bios/gba_bios.bin when there is none. A .7z or .rar is read by the system's bsdtar (tar on
Windows and macOS, Windows 10's perhaps without RAR5; on Linux the package libarchive-tools). Labels already there are kept
unless --force. The downloads stay in the cache dir; the index is fetched again each run (the cached
one when the server does not answer). Each label also names the game's cart shell (cart_shells.py, by
the ROM's game code), a kept one too when its game can be read. Pillow only: setup_app.py's SD card page is this with a window.
"""
import argparse, io, json, os, re, shutil, struct, subprocess, sys, tarfile, tempfile, unicodedata, urllib.request, zipfile, zlib
from PIL import Image

import cart_shells

ART_BASE = "https://art.slot-cfw.fyi/"
# each GBA cart's game code and CRC (libretro-database, CC-BY-SA 4.0): a patched game (a fan
# translation) keeps the code of its original cart, whose label it then gets
SERIALS_URL = ("https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/serial/"
               "Nintendo%20-%20Game%20Boy%20Advance.dat")
MAGIC = b"GART"     # the .ART header (tools/ayaneo/gba/gen_boxart.py, emu/gba/gba_boxart.c)
LW, LH = 352, 181   # the label on a full-size cart (pa_shelf.h's fractions of 480 x 283)
BAYER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
SYSTEM_DIRS = ("gba", "gameboyadvance")   # the console's GBA folders (emu/gba/sd_fat.c k_systems)
NOT_ROOTS = ("gammaos", "saves", "states", "cores", "bios", "boxart", "gba_states", "profiles",   # (not_a_rom_root)
             "system volume information", "lost.dir")
BIOS_SIZE, BIOS_CRC = 16384, 0x81977335   # the GBA's BIOS (No-Intro "[BIOS] Game Boy Advance (World)")


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": "pico-advance-labels"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read()


def is_serials(data):
    return data[:200].lstrip().startswith(b"clrmamepro")


def serial_crcs(text):
    """{game code: [the CRCs of its carts]} from libretro's GBA list (SERIALS_URL)"""
    out = {}
    for code, c in re.findall(r'serial "[A-Z]+-(?:P-)?([0-9A-Z]{4})(?=[-" ])[^"]*"\s*rom \(\s*crc ([0-9A-Fa-f]{8})', text):
        out.setdefault(code, []).append(c.upper())
    return out


def gba_scan(entry):
    """the path of an index entry's GBA label scan, None without one"""
    p = entry.get("support-texture") if isinstance(entry, dict) else None
    return p if isinstance(p, str) and p.startswith("GBA/") and p.endswith(".png") else None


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


def unpack(path):
    """the .gba files in a .7z or .rar as (name, data), by the system's bsdtar; OSError when none can"""
    tools = ["bsdtar", "tar"]
    if os.name == "nt":   # System32's first: a tar earlier on the PATH (Git's) is GNU tar
        tools.insert(0, os.path.join(os.environ.get("SystemRoot", "C:\\Windows"), "System32", "tar.exe"))
    env = dict(os.environ)
    if getattr(sys, "frozen", False) and "LD_LIBRARY_PATH" in env:   # PyInstaller's libraries are not tar's
        orig = env.pop("LD_LIBRARY_PATH_ORIG", None)
        env.pop("LD_LIBRARY_PATH")
        if orig is not None:
            env["LD_LIBRARY_PATH"] = orig
    why = ""
    with tempfile.TemporaryDirectory() as d:
        # Windows' tar takes no file name outside the code page, nor (before libarchive 3.8) writes one:
        # the archive goes in under a plain name and comes out as a pax tar (names in UTF-8), read here
        a = "in" + os.path.splitext(path)[1].lower()
        shutil.copyfile(path, os.path.join(d, a))
        for t in tools:
            try:
                r = subprocess.run([t, "-c", "-f", "out.tar", "--format", "pax", "@" + a], cwd=d, env=env,
                                   stdin=subprocess.DEVNULL, capture_output=True,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            except OSError:
                continue
            if r.returncode:
                if t != "tar" or sys.platform == "darwin":   # (Linux's and Git's tar is GNU tar: no @archive)
                    why = why or "%s %s %s" % (os.path.basename(t), r.returncode if 0 <= r.returncode < 256 else "crashed",
                                               (r.stderr.decode("utf-8", "replace").strip().splitlines() or [""])[0][:160])
                continue
            with tarfile.open(os.path.join(d, "out.tar")) as tf:
                ms = sorted((m for m in tf.getmembers()   # (a link: WinRAR's identical files kept once)
                             if (m.isfile() or m.islnk()) and m.name.lower().endswith(".gba")),
                            key=lambda m: m.name)
                return [(unicodedata.normalize("NFC", m.name), tf.extractfile(m).read()) for m in ms]   # (macOS: NFD)
    raise OSError("cannot be opened here" + (" (install bsdtar: libarchive-tools)" if sys.platform.startswith("linux") else
                                             " (unpack it first)" if os.name == "nt" else "") + (": " + why if why else ""))


def named(base, roms):
    """(name, crc) for an archive's ROMs [(name inside, crc)]: one by the archive's name, several by theirs"""
    if len(roms) == 1:
        return [(base, roms[0][1])]
    return [(cut(n.replace("\\", "/").rsplit("/", 1)[-1], ".gba"), c) for n, c in roms]


def hexcrc(data):
    return lambda c="%08X" % zlib.crc32(data): c


class Rom:
    """a game in a file: calling it gives its CRC32 as 8 hex digits, code() its game code (the header's
    four letters at 0xAC, "" when it cannot be read)"""
    def __init__(self, crc, head):
        self.crc, self.head = crc, head

    def __call__(self):
        return self.crc()

    def code(self):
        try:
            return cart_shells.code_of(self.head())
        except Exception:
            return ""


def zip_head(p, member):
    with zipfile.ZipFile(p) as z, z.open(member) as f:
        return f.read(0xB0)


def entries(p):
    """(name, rom) for each game in the file p, named as the console names it; rom is a Rom, or a
    string saying why there is none"""
    fn = os.path.basename(p)
    low = fn.lower()
    if low.endswith(".gba"):
        yield fn[:-4], Rom(lambda: "%08X" % zlib.crc32(open(p, "rb").read()), lambda: open(p, "rb").read(0xB0))
    elif low.endswith(".rar"):
        yield cut(fn[:-4], ".gba"), "a .rar, which the console cannot read: copy it to the card with this program"
    elif low.endswith(".7z"):
        try:
            roms = [(n, Rom(hexcrc(d), lambda d=d: d[:0xB0])) for n, d in unpack(p)]
        except OSError as e:
            yield cut(fn[:-3], ".gba"), "the .7z %s" % e
            return
        yield from named(cut(fn[:-3], ".gba"), roms)
    elif low.endswith(".zip"):
        try:
            with zipfile.ZipFile(p) as z:
                roms = [(zip_name(m), Rom(lambda c=m.CRC: "%08X" % c, lambda m=m.filename: zip_head(p, m)))
                        for m in z.infolist() if not m.is_dir() and m.filename.lower().endswith(".gba")]
        except Exception:   # broken, or a name that is not what its flag says
            yield cut(fn[:-4], ".gba"), "the .zip cannot be read"
            return
        if roms:
            yield from named(cut(fn[:-4], ".gba"), roms)


def games(folder):
    """entries() for each file in folder"""
    for fn in sorted(os.listdir(folder)):
        p = os.path.join(folder, fn)
        if not fn.startswith(".") and os.path.isfile(p):
            yield from entries(p)


def bios(p):
    """the GBA BIOS in the file p (bare or alone in a .zip), else None"""
    low = p.lower()
    try:
        if low.endswith(".bin") and os.path.getsize(p) == BIOS_SIZE:
            data = open(p, "rb").read()
            return data if zlib.crc32(data) == BIOS_CRC else None
        if low.endswith(".zip"):
            with zipfile.ZipFile(p) as z:
                m = z.infolist()
                if len(m) == 1 and m[0].file_size == BIOS_SIZE and m[0].CRC == BIOS_CRC:
                    return z.read(m[0])
    except Exception:
        pass
    return None


def put(path, data):
    with open(path + ".part", "wb") as f:
        f.write(data)
    os.replace(path + ".part", path)


def sources(paths):
    """the files of paths, a folder's searched through (not its boxart, saves... folders)"""
    for p in paths:
        if not os.path.isdir(p):
            yield p
            continue
        for root, dirs, files in os.walk(p):
            dirs[:] = sorted(d for d in dirs if d.lower() not in NOT_ROOTS and not d.startswith("."))
            yield from (os.path.join(root, f) for f in sorted(files) if not f.startswith("."))


def card_dirs(card):
    """(the card's GBA folder, the card): the console's first GBA folder, else roms/gba; a GBA folder
    chosen as the card is itself, the card above it"""
    card = os.path.normpath(card)
    if os.path.basename(card).lower() in SYSTEM_DIRS:
        up = os.path.dirname(card)
        return card, os.path.dirname(up) if os.path.basename(up).lower() == "roms" else up
    dst = game_folders(card)[0]
    if os.path.normcase(os.path.abspath(dst)) == os.path.normcase(os.path.abspath(card)):   # the card has none
        dst = os.path.join(card, "roms", "gba")
    return dst, card


def crcs(p):
    return sorted(c() for _, c in entries(p) if callable(c))


def copy_games(paths, card, say=print):
    """the games in paths copied to the card's GBA folder (card_dirs), a .rar unpacked; a GBA BIOS to
    bios/gba_bios.bin when there is none. An archive without a GBA game is left out (the console would
    list it as a game), and a game the card has another of under the same name is kept as the card's.
    [(GBA folder, [(name, crc)])] for run()"""
    dst, card = card_dirs(card)
    root = os.path.normcase(os.path.abspath(card)).rstrip("\\/")
    on_card = [os.path.normcase(os.path.abspath(p)) in (root, root + os.sep) or
               os.path.normcase(os.path.abspath(p)).startswith(root + os.sep) for p in paths]
    here = jobs_here([p for p, c in zip(paths, on_card) if c])   # the card's own games: labels only
    paths = [p for p, c in zip(paths, on_card) if not c]
    if not paths:
        return here
    os.makedirs(dst, exist_ok=True)
    say("Copying the games to %s" % dst)
    found, copied, same = [], 0, 0
    for p in sources(paths):
        fn = os.path.basename(p)
        low = fn.lower()
        b = bios(p) if low.endswith((".bin", ".zip")) else None
        if b:
            out = os.path.join(card, "bios", "gba_bios.bin")
            if not os.path.exists(out):
                os.makedirs(os.path.dirname(out), exist_ok=True)
                put(out, b)
                say("BIOS put in bios/gba_bios.bin")
            continue
        if not low.endswith((".gba", ".zip", ".7z", ".rar")) or os.path.getsize(p) == 0:
            continue
        if low.endswith(".rar"):
            try:
                roms = unpack(p)
            except OSError as e:
                say("Not copied, the .rar %s: %s" % (e, fn))
                continue
            games = [(name + ".gba", lambda d=d, n=name: put(os.path.join(dst, n + ".gba"), d), [crc()])
                     for (name, crc), (_, d) in zip(named(cut(fn[:-4], ".gba"), [(n, hexcrc(d)) for n, d in roms]), roms)]
        else:
            es = list(entries(p))
            why = [c for _, c in es if isinstance(c, str)]
            if why:   # (an archive this computer cannot read)
                say("Not copied, %s: %s" % (why[0], fn))
                continue
            games = [(fn, lambda p=p, fn=fn: (shutil.copyfile(p, os.path.join(dst, fn) + ".part"),
                                              os.replace(os.path.join(dst, fn) + ".part", os.path.join(dst, fn))),
                      sorted(c() for _, c in es if callable(c)))]
        if not any(want for _, _, want in games):
            say("Not copied, no GBA game inside: " + fn)
            continue
        for name, write, want in games:
            out = os.path.join(dst, name)
            if not os.path.exists(out):
                write()
                copied += 1
                say("Copied: " + cut(cut(cut(name, ".zip"), ".7z"), ".gba"))
            elif os.path.samefile(p, out) or crcs(out) == want:
                same += 1
            else:
                say("Not copied, the card has another game named " + name)
            found += list(entries(out))
    say("Games: %d copied, %d already on the card" % (copied, same))
    return here + [(dst, found)]


def jobs_here(paths):
    """[(folder, [(name, crc)])] for run(), the labels beside the games: a folder's GBA folders
    (game_folders), a file's own games"""
    out = {}
    for p in paths:
        if os.path.isdir(p):
            for f in game_folders(p):
                out[f] = list(games(f))
        else:
            f = os.path.dirname(os.path.abspath(p))
            out.setdefault(f, []).extend(entries(p))
    return list(out.items())


def patched_crcs(index):
    """slot's hacks and fan translations: entries by name, each with the CRCs of its patched ROMs.
    {crc: entry}"""
    return {c: e for e in index.values() if isinstance(e, dict) and isinstance(e.get("crcs"), list)
            for c in e["crcs"] if isinstance(c, str)}


def run(jobs, cache, force=False, base=None, say=print):
    """labels for the games of jobs [(folder, [(name, crc)])], in each folder's boxart; say gets each
    line to show. (made, kept, missed)"""
    base = base or {}
    os.makedirs(cache, exist_ok=True)
    say("Reading the label list from slot's art server...")
    index = cached(cache, "index.json", [ART_BASE + "index.json"], is_index, fresh=True)
    if index is None:
        say("No connection to the art server, and no saved copy of its list. Check the internet connection.")
        return 0, 0, []
    index = json.loads(index)
    patched = patched_crcs(index)
    serials = None   # libretro's list, read at the first game it is needed for
    made, kept, missed = 0, 0, []
    for folder, found in jobs:
        say("%s: %d games" % (os.path.normpath(folder), len(found)))
        for name, crc in found:
            out = os.path.join(folder, "boxart", name + ".ART")
            code = crc.code() if isinstance(crc, Rom) else ""
            shell = cart_shells.shell_of(code)
            if os.path.exists(out) and not force:
                try:   # a label made before the shells gets its game's now (when the game can be read)
                    art = open(out, "rb").read()
                    if code and cart_shells.shell_in(art) != shell and art[:4] == MAGIC:
                        put(out, cart_shells.with_shell(art, shell))
                except (OSError, struct.error):
                    pass
                kept += 1
                continue
            if isinstance(crc, str):
                missed.append("%s: %s" % (name, crc))
                continue
            crc = base.get(name) or crc()
            path = gba_scan(index.get(crc)) or gba_scan(patched.get(crc))
            if not path and code:   # a translation or hack: the original cart's label, by the game code
                if serials is None:
                    s = cached(cache, "gba-serial.dat", [SERIALS_URL], is_serials, fresh=True)
                    serials = serial_crcs(s.decode("utf-8", "replace")) if s else {}
                # the code's own carts, then the same game's in another region (the 4th letter): a
                # translation may change J to E (ASBJ to ASBE), a code no cart has; Japan's first
                same = [k for k in serials if k[:3] == code[:3] and k != code]
                same.sort(key=lambda k: ("JEP" + k[3]).index(k[3]))
                for c in [c for k in [code] + same for c in serials.get(k, [])]:
                    if gba_scan(index.get(c)):
                        crc, path = c, gba_scan(index.get(c))
                        break
            if not path:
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
            put(out, art + cart_shells.label_trailer(shell))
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
    ap.add_argument("--copy-to")
    ap.add_argument("--base", action="append", default=[])
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    base = {}
    for b in a.base:   # "<game name>=<crc>", the name with or without .gba
        name, crc = b.rsplit("=", 1)
        base[cut(name, ".gba")] = "%08X" % int(crc, 16)
    jobs = copy_games([a.roms], a.copy_to) if a.copy_to else jobs_here([a.roms])
    run(jobs, a.cache, a.force, base)


if __name__ == "__main__":
    main()
