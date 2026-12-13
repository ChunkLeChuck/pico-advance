#!/usr/bin/env python3
"""Pico Advance Setup's card step: the release's card files (the setup's sdcard folder, the same
files as the sdcard zip) onto a microSD card. It only adds and replaces Pico Advance's own files:
nothing is deleted or formatted, and the player's files (games, saves, states, labels, the BIOS,
settings, Wi-Fi networks, the RetroAchievements account) are not in the release, so they are never
written. gammaos/boot.cfg, the start choice a player may edit, is kept on a card that has Pico
Advance. Each file goes to a .part first and is renamed over the old one, so a card pulled out midway
keeps whole files. Used by setup_app.py; test_setup.py tests it."""
import os, shutil, sys

KEEP_IF_THERE = ("gammaos/boot.cfg",)   # the player's: written only where missing


def files(src):
    """the release's card files, as card paths with "/" (sorted)"""
    out = []
    for d, _, fs in os.walk(src):
        for f in fs:
            out.append(os.path.relpath(os.path.join(d, f), src).replace(os.sep, "/"))
    return sorted(out)


def version(folder):
    """the Pico Advance version of a card or of the release's card files, from the README's first
    line ("... release 1.0.0 (commit abc1234)"), None without one"""
    try:
        with open(os.path.join(folder, "README.txt"), encoding="utf-8", errors="replace") as f:
            line = f.readline()
    except OSError:
        return None
    if not line.startswith("Pico Advance") or " release " not in line:
        return None
    return line.split(" release ", 1)[1].split(" ")[0].strip() or None


def kind(card):
    """"pico": the card has Pico Advance (its README); "gammaos": a gammaos folder, but not Pico
    Advance's (GammaOS Pico's); "empty": no files; "other": files, but neither"""
    if version(card):
        return "pico"
    if os.path.isdir(os.path.join(card, "gammaos")):
        return "gammaos"
    try:
        names = [n for n in os.listdir(card) if n.lower() not in ("system volume information", ".fseventsd",
                                                                    ".spotlight-v100", ".trashes", ".ds_store")
                 and not n.startswith("._")]   # (macOS's own files on a card it has opened)
    except OSError:
        return "empty"
    return "other" if names else "empty"


def _fs_windows(root):
    """(file system name, removable) of a Windows drive, (None, None) when it cannot be read"""
    try:
        import ctypes
        k = ctypes.windll.kernel32
        name = ctypes.create_unicode_buffer(64)
        if not k.GetVolumeInformationW(ctypes.c_wchar_p(root), None, 0, None, None, None, name, 64):
            return None, None
        return name.value, k.GetDriveTypeW(ctypes.c_wchar_p(root)) == 2   # DRIVE_REMOVABLE
    except Exception:
        return None, None


# the file systems the console reads, as mount tables name them (not fuseblk: exfat-fuse's, but also
# NTFS's; such a card is chosen with "Other folder...")
CARD_FS = ("vfat", "msdos", "exfat", "fat32", "fat")


def _mounts_text(text, linux):
    """(mount point, file system) of each line of /proc/mounts (linux) or of macOS's mount output"""
    import re
    out = []
    for line in text.splitlines():
        if linux:
            p = line.split()
            if len(p) >= 3:
                out.append((re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), p[1]), p[2].lower()))
        elif " on " in line and " (" in line.split(" on ", 1)[1]:   # /dev/disk4s1 on /Volumes/NO NAME (msdos, ...)
            point, rest = line.split(" on ", 1)[1].rsplit(" (", 1)
            out.append((point, rest.split(",")[0].strip().lower()))
    return out


def _candidates():
    """mount points of FAT32 or exFAT drives that are not the computer's own: on Windows removable and
    fixed drives other than the system's (not network or optical ones, which can take long to answer);
    on Linux the desktop's mounts of removable drives (/media, /run/media); on macOS /Volumes"""
    if sys.platform == "win32":
        out = []
        sysdrive = os.environ.get("SystemDrive", "C:").upper()
        try:
            import ctypes
            k = ctypes.windll.kernel32
            old = k.SetErrorMode(1)   # SEM_FAILCRITICALERRORS: an empty card reader gives no "no disk" box
            try:
                mask = k.GetLogicalDrives()
                for i in range(3, 26):   # D: to Z:
                    letter = chr(ord("A") + i)
                    if not mask & (1 << i) or letter + ":" == sysdrive or \
                            k.GetDriveTypeW(ctypes.c_wchar_p(letter + ":\\")) not in (2, 3):   # removable, fixed
                        continue
                    fs, _ = _fs_windows(letter + ":\\")
                    if fs and fs.upper() in ("FAT32", "EXFAT", "FAT"):
                        out.append(letter + ":\\")
            finally:
                k.SetErrorMode(old)
        except Exception:
            pass
        return out
    linux = sys.platform.startswith("linux")
    try:
        if linux:
            with open("/proc/mounts", encoding="utf-8", errors="replace") as f:
                text = f.read()
        else:
            import subprocess
            text = subprocess.run(["/sbin/mount"], capture_output=True, text=True, timeout=5).stdout
        tops = ("/media/", "/run/media/") if linux else ("/Volumes/",)
        return [p for p, fs in _mounts_text(text, linux) if fs in CARD_FS and p.startswith(tops)]
    except Exception:
        return []


def find_cards():
    """the SD cards on this computer, as [(path, what it holds)] in the order of their paths (drive
    letters); a card that cannot be read is left out; never raises"""
    found = []
    for p in _candidates():
        try:
            os.listdir(p)
            k = kind(p)
        except Exception:
            continue
        found.append((p, ("Pico Advance %s" % version(p)) if k == "pico" else
                      {"gammaos": "GammaOS Pico", "empty": "empty", "other": "other files"}[k]))
    return found


def check(card, src):
    """(problems, warnings) for card: a problem stops the copy, a warning asks the player first"""
    problems, warnings = [], []
    card = os.path.abspath(card)
    if not os.path.isdir(card):
        return ["The card was not found: %s" % card], []
    sysdrive = os.path.abspath(os.environ.get("SystemDrive", "C:") + "\\") if sys.platform == "win32" else "/"
    if os.path.normcase(card.rstrip("\\/") or "/") == os.path.normcase(sysdrive.rstrip("\\/") or "/") or \
            os.path.normcase(card) == os.path.normcase(os.path.expanduser("~")):
        problems.append("This is your computer's own drive, not an SD card. Choose the SD card.")
    if sys.platform == "win32":
        fs, removable = _fs_windows(os.path.splitdrive(card)[0] + "\\")
        if fs and fs.upper() not in ("FAT32", "EXFAT", "FAT"):
            problems.append("The card is formatted %s. The console reads only exFAT and FAT32. Format the card "
                            "as exFAT in File Explorer (right-click its drive, Format...), which erases it, "
                            "then choose it again." % fs)
        if removable is False:
            warnings.append("Windows does not list this drive as removable. Some built-in card readers look like "
                            "this, but check that it is the SD card.")
    if not os.path.ismount(card):
        warnings.append("This is a folder, not the top of a drive. The console finds Pico Advance only at the "
                        "top of the card (for example E:\\), not in a folder.")
    # what the files grow by, plus room for the largest one's .part beside its old copy, plus 1 MB
    # for the file system's own rounding
    need = biggest = 0
    for f in files(src):
        old, size = os.path.join(card, *f.split("/")), os.path.getsize(os.path.join(src, f))
        need += max(0, size - (os.path.getsize(old) if os.path.isfile(old) else 0))
        biggest = max(biggest, size)
    need += biggest + (1 << 20)
    try:
        free = shutil.disk_usage(card).free
        if free < need:
            problems.append("The card has %.1f MB free; Pico Advance needs %.1f MB." % (free / 1e6, need / 1e6))
    except OSError:
        pass
    return problems, warnings


def copy(src, card, say=print):
    """the release's card files onto card; (added, replaced, kept) counts. OSError on a write that fails.
    KEEP_IF_THERE is kept only on a Pico Advance card (another's boot.cfg is not the player's choice
    for Pico Advance)"""
    added = replaced = kept = 0
    ours = kind(card) == "pico"
    # README.txt last: it makes the card read as Pico Advance (kind, version), so a copy stopped
    # midway leaves a card that is set up again whole, its boot.cfg too
    for rel in sorted(files(src), key=lambda r: r == "README.txt"):
        a = os.path.join(src, *rel.split("/"))
        b = os.path.join(card, *rel.split("/"))
        if ours and os.path.exists(b) and rel in KEEP_IF_THERE:
            kept += 1
            continue
        there = os.path.exists(b)
        os.makedirs(os.path.dirname(b), exist_ok=True)
        try:
            shutil.copyfile(a, b + ".part")
            if os.path.getsize(b + ".part") != os.path.getsize(a):
                raise OSError("%s was not written whole (the card may be full or failing)" % rel)
            os.replace(b + ".part", b)
        except OSError:
            try:
                os.remove(b + ".part")
            except OSError:
                pass
            raise
        if there:
            replaced += 1
        else:
            added += 1
    if not os.path.exists(os.path.join(card, "roms")):   # where the games go (a card with its own GBA folder keeps it)
        os.makedirs(os.path.join(card, "roms", "gba"))
    say("Card files: %d added, %d replaced, %d kept as they were" % (added, replaced, kept))
    return added, replaced, kept
