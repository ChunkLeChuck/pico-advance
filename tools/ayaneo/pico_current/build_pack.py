#!/usr/bin/env python3
"""
Build the card pack of the Current menu theme for one screen size.

    build_pack.py <W>x<H> <out.pack> [--igm <igm.pack>] [--slot <dir>]

Needs Pillow and NumPy.

The layout is drawn in design units, 720 units tall (pico_current.c works in the same units),
so everything here is rendered at the exact pixel size the LK draws it at, for this screen.

Pack: ["SNSZ"][u32 raw length][u32 compressed length][raw deflate of]:
  header   'PCUR', u32 version, u32 entry count, u32 screen W | H << 16
  entries  48 bytes each: char name[32], u16 type, u16 flags, u16 w, u16 h, u32 offset, u32 length
  type 1   image: u16 RGB565[w*h], then u8 alpha[w*h] when flags & 1
  type 2   alpha mask: u8 alpha[w*h] (drawn in a colour)
  type 3   font: see write_font
  type 4   text: UTF-8, no terminator
  type 5   sound: s16 little-endian mono at 48 kHz (Pico Advance's cart sounds)
  an image with flags & 2 is u8 R, G, B[w*h], opaque (Pico Advance's table)
Offsets are from the start of the raw pack and 4-byte aligned.
"""
import argparse, os, struct, sys, zlib
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import fontsrc

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "pico_advance"))
import cart_shells   # noqa: E402  (the label program's shell table)
ART = os.path.join(HERE, "art")
SYSTEMS = ["gb", "gbc", "gba", "snes", "genesis", "sms", "gg", "sg", "nes"]
T_IMAGE, T_MASK, T_FONT, T_TEXT, T_SOUND = 1, 2, 3, 4, 5
CHARS = [c for c in range(0x20, 0x7F)] + [c for c in range(0xA0, 0x100)] + [0x2022, 0x2026]

# font roles: (name, size in units, weight)
FONTS = [
    ("brand", 16, "SemiBold"), ("sub", 15, "Light"), ("realm", 15, "Medium"),
    ("rail", 16, "Regular"), ("railf", 16, "Medium"),
    ("tag13", 13, "SemiBold"), ("tag11", 11, "SemiBold"),
    ("count", 21, "Regular"), ("lib", 19, "Light"), ("button", 15, "SemiBold"),
    ("row", 22, "Regular"), ("rowf", 22, "Medium"), ("info", 15, "Regular"),
    ("srow", 21, "Regular"), ("srowf", 21, "Medium"), ("sval", 16, "Regular"),
    ("dname", 29, "Regular"), ("dnum", 38, "Light"), ("dunit", 20, "Light"),
    ("hintc", 10, "SemiBold"), ("hint", 13, "Medium"), ("empty", 19, "Light"),
]


class Pack:
    def __init__(self):
        self.entries, self.data = [], bytearray()

    def add(self, name, kind, w, h, payload, flags=0):
        assert len(name) < 32, name
        while len(self.data) % 4:
            self.data.append(0)
        self.entries.append((name, kind, flags, w, h, len(self.data), len(payload)))
        self.data += payload

    def image(self, name, im):
        a = np.asarray(im.convert("RGBA")).astype(np.uint16)
        h, w = a.shape[:2]
        rgb = ((a[:, :, 0] >> 3) << 11) | ((a[:, :, 1] >> 2) << 5) | (a[:, :, 2] >> 3)
        alpha = a[:, :, 3].astype(np.uint8)
        has_alpha = bool((alpha != 255).any())
        payload = rgb.astype("<u2").tobytes() + (alpha.tobytes() if has_alpha else b"")
        self.add(name, T_IMAGE, w, h, payload, 1 if has_alpha else 0)

    def image24(self, name, im):
        rgb = im.convert("RGB")
        self.add(name, T_IMAGE, rgb.width, rgb.height, rgb.tobytes(), 2)

    def mask(self, name, im):
        a = im.getchannel("A") if im.mode == "RGBA" else im.convert("L")
        self.add(name, T_MASK, a.width, a.height, a.tobytes())

    def text(self, name, s):
        self.add(name, T_TEXT, 0, 0, s.encode("utf-8"))

    def write(self, path, screen):
        hdr = struct.pack("<4sIII", b"PCUR", 1, len(self.entries), screen[0] | (screen[1] << 16))
        table = bytearray()
        base = len(hdr) + 48 * len(self.entries)
        for name, kind, flags, w, h, off, ln in self.entries:
            table += struct.pack("<32sHHHHII", name.encode(), kind, flags, w, h, base + off, ln)
        raw = hdr + bytes(table) + bytes(self.data)
        comp = zlib.compressobj(9, zlib.DEFLATED, -15)
        z = comp.compress(raw) + comp.flush()
        os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
        with open(path, "wb") as f:
            f.write(struct.pack("<4sII", b"SNSZ", len(raw), len(z)) + z)
        return len(raw), len(z)


def fit(im, bw, bh):
    """Scale to fit inside bw x bh, keeping the aspect (never upscaled past the box)."""
    k = min(bw / im.width, bh / im.height)
    return im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS)


def name_codes():
    """The code points of the languages' names beyond CHARS, each with the CJK face it is drawn in:
    every menu font carries them, so the Language row shows each language in its own letters."""
    have, out = set(CHARS), {}
    for text, face in fontsrc.native_names():
        for ch in text:
            if ord(ch) not in have and ord(ch) not in out:
                out[ord(ch)] = face
    return sorted(out.items())


def write_font(pack, name, path, px, weight=None):
    """Font entry: u16 px, ascent, descent, count, atlas w, atlas h, kern count, pad;
    then per glyph u32 code, s16 xoff, s16 yoff (from the pen at the baseline), u16 x, y, w, h,
    u32 advance (1/64 px); then kerning u32 (first << 16 | second), s32 (1/64 px), sorted;
    then the u8 atlas. CHARS come first at fixed places; with a weight, the languages' names'
    letters follow, sorted (from the Noto fonts where Inter has none)."""
    f = ImageFont.truetype(path, px)
    asc, desc = f.getmetrics()
    glyphs = []
    for c in CHARS:
        ch = chr(c)
        bb = f.getbbox(ch, anchor="ls")
        w, h = max(0, bb[2] - bb[0]), max(0, bb[3] - bb[1])
        im = None
        if w and h:
            im = Image.new("L", (w, h), 0)
            ImageDraw.Draw(im).text((-bb[0], -bb[1]), ch, font=f, fill=255, anchor="ls")
        glyphs.append([c, bb[0], bb[1], w, h, round(f.getlength(ch) * 64), im])
    if weight:
        for c, face in name_codes():
            g = fontsrc.glyph(c, weight, px, face)
            if not g:
                raise SystemExit("no font has U+%04X (a language's name): run subset_fonts.py" % c)
            glyphs.append(g)
    atlas = fontsrc.shelf_pack(glyphs)
    aw, ah = atlas.size
    kern = []
    base = {c: f.getlength(chr(c)) for c in range(0x20, 0x7F)}
    for a in range(0x21, 0x7F):
        for b in range(0x21, 0x7F):
            k = f.getlength(chr(a) + chr(b)) - base[a] - base[b]
            if abs(k) >= 0.25:
                kern.append(((a << 16) | b, round(k * 64)))
    blob = bytearray(struct.pack("<HHHHHHHH", px, asc, desc, len(glyphs), aw, ah, len(kern), 0))
    for c, xo, yo, w, h, adv, im, gx, gy in glyphs:
        blob += struct.pack("<IhhHHHHI", c, xo, yo, gx, gy, w, h, adv)
    for key, k in sorted(kern):
        blob += struct.pack("<Ii", key, k)
    blob += atlas.tobytes()
    pack.add(name, T_FONT, aw, ah, bytes(blob))


def soft_ellipse(w, h, stops):
    """A radial alpha ramp filling a w x h ellipse: stops of (radius 0..1, alpha 0..1)."""
    im = Image.new("L", (w, h), 0)
    px = im.load()
    for y in range(h):
        for x in range(w):
            r = (((x + .5) / w * 2 - 1) ** 2 + ((y + .5) / h * 2 - 1) ** 2) ** .5
            a = 0.0
            for (r0, a0), (r1, a1) in zip(stops, stops[1:]):
                if r0 <= r <= r1:
                    a = a0 + (a1 - a0) * (r - r0) / (r1 - r0)
                    break
            px[x, y] = round(255 * a)
    return im


def ring(d, stroke, scale=4):
    """An antialiased circle outline, d px across."""
    big = Image.new("L", (d * scale, d * scale), 0)
    dr = ImageDraw.Draw(big)
    s = stroke * scale
    dr.ellipse((s / 2, s / 2, d * scale - s / 2, d * scale - s / 2), outline=255, width=max(1, round(s)))
    return big.resize((d, d), Image.LANCZOS)


def pill(w, h, rad, stroke, scale=4):
    big = Image.new("L", (w * scale, h * scale), 0)
    dr = ImageDraw.Draw(big)
    s = stroke * scale
    dr.rounded_rectangle((s / 2, s / 2, w * scale - s / 2, h * scale - s / 2), radius=rad * scale,
                         outline=255, width=max(1, round(s)))
    return big.resize((w, h), Image.LANCZOS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("size")
    ap.add_argument("out")
    ap.add_argument("--igm", help="also write the in-game menu's pack here")
    ap.add_argument("--slot", help="Pico Advance's cart shelf: slot's art and sounds (tools/pico_advance/slot)")
    a = ap.parse_args()
    W, H = (int(v) for v in a.size.lower().split("x"))
    s = H / 720.0                       # px per design unit
    uw = W / s                          # the layout's width in units
    p = max(38.0, uw * .048)            # side margin
    u = lambda v: max(1, round(v * s))
    pack = Pack()

    hw_w, hw_h = uw * .45, 720 * .40     # the hardware stage
    logo_w = min(uw * .39, 414)
    strip_w = min(123.0, (uw - 2 * p - 121) / len(SYSTEMS) - 19)
    lib_w = min(uw * .46, 440)
    art_w = min(uw * .34, 393)
    for sname in SYSTEMS:
        hw = Image.open(os.path.join(ART, "hardware", sname + ".png")).convert("RGBA")
        pack.image("hw_" + sname, fit(hw, u(hw_w), u(hw_h)))
        lg = Image.open(os.path.join(ART, "logos", sname + ".png")).convert("RGBA")
        pack.mask("logo_" + sname, fit(lg, u(logo_w), u(83)))
        pack.mask("slogo_" + sname, fit(lg, u(strip_w), u(33)))
        pack.mask("llogo_" + sname, fit(lg, u(lib_w), u(58)))
        pack.mask("alogo_" + sname, fit(lg, u(art_w * .72), u(64)))   # no box art: the mark in the art box

    for name, size in (("games", 34), ("resume", 34), ("settings", 34)):
        im = Image.open(os.path.join(ART, "icons", name + ".png"))
        pack.mask("ic_%s_f" % name, im.resize((u(size), u(size)), Image.LANCZOS))
        pack.mask("ic_%s" % name, im.resize((u(29), u(29)), Image.LANCZOS))
    for name in ("library", "play"):
        pack.mask("ic_" + name, Image.open(os.path.join(ART, "icons", name + ".png")).resize((u(18), u(18)), Image.LANCZOS))
    for name in ("sun", "sound", "bfi", "display", "colour", "power", "mute", "language", "clock"):
        pack.mask("ic_" + name, Image.open(os.path.join(ART, "icons", name + ".png")).resize((u(39), u(39)), Image.LANCZOS))
    # the Settings subsections (BIOS boot, game resume), About (the GammaOS mark) and the chevron of
    # a row that opens one
    for name, src in (("bios", "system"), ("rsm", "resume"), ("about", "gamma")):
        pack.mask("ic_" + name, Image.open(os.path.join(ART, "icons", src + ".png")).resize((u(39), u(39)), Image.LANCZOS))
    pack.mask("ic_chev", Image.open(os.path.join(ART, "icons", "chev.png")).resize((u(16), u(16)), Image.LANCZOS))
    pack.mask("gamma", Image.open(os.path.join(ART, "icons", "gamma.png")).resize((u(26), u(26) * 128 // 128), Image.LANCZOS))

    pack.mask("shadow", soft_ellipse(u(hw_w * .9), u(hw_h * .26), [(0, .48), (.64, .16), (1, 0)]))
    pack.mask("glow", soft_ellipse(u(90), u(58), [(0, .16), (1, 0)]))
    pack.mask("hint_ring", ring(u(16.6), 1.2 * s))
    pack.mask("hint_pill", pill(u(27), u(16), 4 * s, 1.1 * s))

    fdir = os.path.join(ART, "fonts")
    for name, size, weight in FONTS:
        write_font(pack, "f_" + name, os.path.join(fdir, "Inter-%s.ttf" % weight), u(size), weight)

    if a.slot:
        slot_art(pack, a.slot, W, H)

    raw, z = pack.write(a.out, (W, H))
    print("current pack %dx%d: %d entries, %d bytes (%d raw)" % (W, H, len(pack.entries), z, raw))
    if a.igm:
        igm_pack(a.igm, W, H, u)


# Pico Advance's cart shelf (documentation/pico-advance-shelf.md, emu/gba/pa_shelf.h): slot's art,
# drawn for a 720 x 480 screen, scaled by H / 480 for this 3:2 one
BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0


def dither565(im):
    """An ordered dither ahead of the RGB565 cut (Pack.image drops the low bits): no bands."""
    a = np.asarray(im.convert("RGBA")).astype(np.float64)
    h, w = a.shape[:2]
    t = np.tile(BAYER, (h // 4 + 1, w // 4 + 1))[:h, :w]
    for ch, step in ((0, 8), (1, 4), (2, 8)):
        a[:, :, ch] = np.minimum(a[:, :, ch] + t * step, 255)
    return Image.fromarray(a.astype(np.uint8), "RGBA")


def tint(im, rgb):
    """slot's grey shell (mid grey is the colour) in another colour: darker greys darken it towards
    black, lighter ones lighten it towards white."""
    a = np.asarray(im.convert("RGBA")).astype(np.float64)
    base = a[:, :, :3].mean(axis=2)
    for ch in range(3):
        c = float(rgb[ch])
        a[:, :, ch] = np.where(base >= 128, c + (255 - c) * (base - 128) / 127, c * base / 128)
    return Image.fromarray(np.clip(np.round(a), 0, 255).astype(np.uint8), "RGBA")


def clear(im):
    """slot's clear plastic: 80 % of the shell's own alpha"""
    a = np.asarray(im).copy()
    a[:, :, 3] = (a[:, :, 3].astype(np.uint16) * 204 // 255).astype(np.uint8)
    return Image.fromarray(a, "RGBA")


# a favorite's sticker, in the style of the ones on slot's table: k black, y gold, w its shine
STAR = """
.......k.......
......kyk......
......kyk......
.....kyyyk.....
kkkkkkyyykkkkkk
kyyywwyyyyyyyyk
.kyywyyyyyyyyk.
..kyyyyyyyyyk..
...kyyyyyyyk...
...kyyyyyyyk...
..kyyyyyyyyyk..
..kyyyykyyyyk..
.kyyykk.kkyyyk.
.kykk.....kkyk.
.kk.........kk.
""".split()
STAR_INK = {"k": (10, 9, 9), "y": (228, 172, 22), "w": (244, 232, 196)}


def star(size):
    """STAR as a sticker, size px across: a pale cut edge round it, a little turned, some grain, and
    a soft shadow in 3 px around it."""
    px, m, r = 32, 3, 40                 # drawn at 32 px a pixel, 3 pixels free, the edge 40 px wide
    cut = Image.new("L", ((len(STAR[0]) + 2 * m) * px, (len(STAR) + 2 * m) * px), 0)
    art = Image.new("RGB", cut.size, (176, 171, 158))
    dc, da = ImageDraw.Draw(cut), ImageDraw.Draw(art)
    for j, row in enumerate(STAR):
        for i, c in enumerate(row):
            if c != ".":
                x0, y0 = (i + m) * px, (j + m) * px
                x1, y1 = x0 + px - 1, y0 + px - 1
                dc.rounded_rectangle((x0 - r, y0 - r, x1 + r, y1 + r), radius=r, fill=255)
                da.rectangle((x0, y0, x1, y1), fill=STAR_INK[c])
    im = art.convert("RGBA")
    im.putalpha(cut)
    im = im.rotate(-9, Image.BICUBIC, expand=True)
    im = im.crop(im.getchannel("A").getbbox())
    k = size / max(im.size)
    im = im.resize((round(im.width * k), round(im.height * k)), Image.LANCZOS)
    a = np.asarray(im).astype(np.float64)
    grain = np.random.RandomState(7).normal(0, 9, a.shape[:2])
    grain[a[:, :, :3].max(axis=2) < 60] *= .25      # the black stays black
    a[:, :, :3] = np.clip(a[:, :, :3] + grain[:, :, None], 0, 255)
    im = Image.fromarray(a.astype(np.uint8), "RGBA")
    out = Image.new("RGBA", (im.width + 6, im.height + 6), (0, 0, 0, 0))
    shadow = Image.new("L", out.size, 0)
    shadow.paste(im.getchannel("A"), (3, 4))
    out.putalpha(shadow.filter(ImageFilter.GaussianBlur(1.3)).point(lambda v: v * 120 // 255))
    out.alpha_composite(im, (3, 3))
    return out


def slot_art(pack, sdir, W, H):
    assert W * 480 == H * 720, "slot's art is drawn for a 3:2 screen"
    k = H / 480.0
    op = lambda n: Image.open(os.path.join(sdir, n)).convert("RGBA")
    pack.image24("sl_wood", op("background_default.png").resize((W, H), Image.LANCZOS))
    for name, src in (("sl_back", "slot_back_dark.png"), ("sl_front", "slot_front_dark.png")):
        pack.image(name, dither565(op(src).resize((W, round(58 * k)), Image.LANCZOS)))
    for i, (_, rgb, finish) in enumerate(cart_shells.SHELLS):   # sl_shell, sl_sh1, sl_sh2, ...
        shell = tint(op("gba_neutral.png"), rgb)
        if finish == cart_shells.CLEAR:   # slot's clear carts: the board seen through the plastic
            shell = Image.alpha_composite(Image.alpha_composite(
                clear(tint(op("gba_interior.png"), rgb)), op("board.png")), clear(shell))
        shell = shell.resize((round(360 * k), round(212 * k)), Image.LANCZOS)
        pack.image("sl_sh%d" % i if i else "sl_shell", dither565(shell))
    pack.image("sl_star", dither565(star(round(33 * k))))
    for name in ("insert", "eject"):
        with open(os.path.join(sdir, name + ".pcm"), "rb") as f:
            pack.add("sn_" + name, T_SOUND, 0, 0, f.read())


# the in-game menu's own small pack: it is loaded while a game runs, when the menu's pack is gone
IGM_FONTS = ["brand", "sub", "realm", "tag11", "tag13", "srow", "srowf", "sval", "dname", "info", "hint", "hintc"]
IGM_ICONS = ["play", "save", "load", "display", "sound", "speed", "system", "reset", "exit"]


def igm_pack(out, W, H, u):
    pack = Pack()
    for name in IGM_ICONS:
        im = Image.open(os.path.join(ART, "icons", name + ".png"))
        pack.mask("ig_" + name, im.resize((u(22), u(22)), Image.LANCZOS))
    for name in ("chev", "back"):
        im = Image.open(os.path.join(ART, "icons", name + ".png"))
        pack.mask("ig_" + name, im.resize((u(16), u(16)), Image.LANCZOS))
    pack.mask("gamma", Image.open(os.path.join(ART, "icons", "gamma.png")).resize((u(26), u(26)), Image.LANCZOS))
    pack.mask("hint_ring", ring(u(16.6), 1.2 * H / 720.0))
    pack.mask("hint_pill", pill(u(27), u(16), 4 * H / 720.0, 1.1 * H / 720.0))
    fdir = os.path.join(ART, "fonts")
    roles = {name: (size, weight) for name, size, weight in FONTS}
    for name in IGM_FONTS:
        size, weight = roles[name]
        write_font(pack, "f_" + name, os.path.join(fdir, "Inter-%s.ttf" % weight), u(size), weight)
    raw, z = pack.write(out, (W, H))
    print("in-game pack %dx%d: %d entries, %d bytes (%d raw)" % (W, H, len(pack.entries), z, raw))


if __name__ == "__main__":
    main()
