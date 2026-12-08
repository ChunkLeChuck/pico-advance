"""The GBA cart shells: which plastic each game came in, by its game code (the ROM header's four
letters at 0xAC). The label program writes a game's shell number after its label's pixels
(label_trailer); the card pack holds one picture of each shell (build_pack.py), the shelf draws the
one the label names. Most GBA carts are the dark grey of shell 0; the games below came in another.
The games and colours follow slot's table (github.com/slot-cfw/slot, crates/slot-ui/src/shell.rs).

A shell's number is its place in SHELLS: add new ones at the end, never in between (cards keep the
numbers their labels were written with).
"""
import struct

SOLID, CLEAR = 0, 1   # clear: see-through plastic over the board

SHELLS = [            # (name, colour, finish)
    ("charcoal", (0x38, 0x38, 0x3D), SOLID),   # 0: the usual GBA cart
    ("ruby", (0xC2, 0x33, 0x2E), CLEAR),
    ("sapphire", (0x2F, 0x5C, 0xC0), CLEAR),
    ("emerald", (0x39, 0x9C, 0x3C), CLEAR),
    ("firered", (0xD8, 0x52, 0x24), SOLID),
    ("leafgreen", (0x63, 0xB0, 0x44), SOLID),
    ("clear", (0xD9, 0xDB, 0xD8), CLEAR),       # Boktai: the sun sensor shows through
    ("drill dozer", (0xA9, 0x51, 0x3B), SOLID),
    ("yoshi", (0x2F, 0x8F, 0x4E), SOLID),
    ("smoke", (0x5F, 0x62, 0x64), CLEAR),       # WarioWare: Twisted!
    ("white", (0xEC, 0xEE, 0xE8), SOLID),       # Mawaru Made in Wario (Japan)
    ("video", (0xC6, 0xC6, 0xC9), SOLID),       # Game Boy Advance Video
]

# a code's four letters first, then its first three (every region), then its first letter
CODES = {
    "AXV": 1, "AXP": 2, "BPE": 3, "BPR": 4, "BPG": 5,
    "U3I": 6, "U32": 6, "U33": 6,
    "V49": 7, "KYGE": 8, "KYGP": 8, "RZW": 9, "RZWJ": 10,
}
FIRST = {"M": 11}

TRAILER = b"SHEL"   # after a label's pixels: "SHEL", the shell's number, three zero bytes


def shell_of(code):
    """the shell number of a game code (4 letters; anything else is shell 0)"""
    if not isinstance(code, str) or len(code) != 4 or not code.isalnum():
        return 0
    return CODES.get(code, CODES.get(code[:3], FIRST.get(code[0], 0)))


def code_of(head):
    """the game code in a ROM's first 0xB0 bytes, "" when there is none"""
    if len(head) < 0xB0:
        return ""
    try:
        return head[0xAC:0xB0].decode("ascii")
    except UnicodeError:
        return ""


def label_trailer(shell):
    return TRAILER + struct.pack("<B3x", shell)


def shell_in(art):
    """the shell number a label (.ART) carries, None without one"""
    if len(art) < 12:
        return None
    w, h = struct.unpack_from("<HH", art, 8)
    off = 12 + w * h * 2
    if len(art) >= off + 8 and art[off:off + 4] == TRAILER:
        return art[off + 4]
    return None


def with_shell(art, shell):
    """the label with this shell number after its pixels (any one there before replaced)"""
    w, h = struct.unpack_from("<HH", art, 8)
    return art[:12 + w * h * 2] + label_trailer(shell)
