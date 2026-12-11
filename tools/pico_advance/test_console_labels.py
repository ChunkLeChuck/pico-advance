#!/usr/bin/env python3
"""The console's label maker (emu/gba/pico_labels.c) against make_labels.py's, on scans made here:

    test_console_labels.py <test_pa_labels binary>

Lossy WebP scans in slot's two sizes, one with round see-through corners (VP8X with ALPH), and the
largest the guard lets through: each must decode and come out close to make_labels.label() (the
filters differ: a tent here, Lanczos there). A scan too wide and a lossless one must be refused.
Then the broken copies of them all through the decoder (fuzz). PA_BREAK=1: the comparison is made
against another scan's label (it must fail)."""
import io, os, random, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_labels  # noqa: E402
from PIL import Image, features  # noqa: E402

LIMIT = 8.0   # the mean difference of a channel (0..255) allowed


def picture(w, h, seed, corners=False):
    rnd = random.Random(seed)
    im = Image.new("RGBA", (w, h))
    px = []
    for y in range(h):
        for x in range(w):
            r, g, b = x * 255 // w, y * 255 // h, (x * y) % 256
            if (x // 24 + y // 24) % 2:
                r, g, b = 255 - r, 255 - g, b // 2
            n = rnd.randrange(-12, 13)
            a = 0 if corners and (min(x, w - 1 - x) + min(y, h - 1 - y)) < 14 else 255
            px.append((max(0, min(255, r + n)), max(0, min(255, g + n)), max(0, min(255, b + n)), a))
    im.putdata(px)
    return im


def webp(im, **kw):
    b = io.BytesIO()
    im.save(b, "WEBP", **kw)
    return b.getvalue()


def channels(art):
    out = []
    for i in range(12, 12 + 352 * 181 * 2, 2):
        v = art[i] | art[i + 1] << 8
        out += [(v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3]
    return out


def main():
    exe = sys.argv[1]
    if not features.check("webp"):
        print("!! this Pillow has no WebP")
        return 1
    brk = os.environ.get("PA_BREAK") == "1"
    good = {
        "600x310": webp(picture(600, 310, 1).convert("RGB"), quality=80),
        "333x171": webp(picture(333, 171, 2).convert("RGB"), quality=80),
        "corners": webp(picture(600, 310, 3, corners=True), quality=80),
        "largest": webp(picture(1024, 512, 4, corners=True), quality=60),
    }
    refused = {
        "too wide": webp(picture(1025, 100, 5).convert("RGB"), quality=80),
        "lossless": webp(picture(64, 64, 6).convert("RGB"), lossless=True),
    }
    fails = 0
    with tempfile.TemporaryDirectory() as t:
        files = []
        for name, data in list(good.items()) + list(refused.items()):
            p = os.path.join(t, name.replace(" ", "_") + ".webp")
            open(p, "wb").write(data)
            files.append(p)
            r = subprocess.run([exe, "label", p, p + ".art"], capture_output=True, text=True)
            if name in refused:
                ok = r.returncode != 0
                print("   %-8s refused: %s" % (name, "yes" if ok else "NO"))
                fails += not ok
                continue
            if r.returncode:
                print("   %-8s did not decode: %s %s" % (name, r.stdout.strip(), r.stderr.strip()[-300:]))
                fails += 1
                continue
            art = open(p + ".art", "rb").read()
            other = good["333x171" if name != "333x171" else "600x310"] if brk else data
            want = make_labels.label(other)
            same_form = art[:12] == want[:12] and len(art) == len(want) + 8 and art[-8:] == b"SHEL\x03\x00\x00\x00"
            a, b = channels(art), channels(want)
            diff = sum(abs(x - y) for x, y in zip(a, b)) / len(a)
            ok = same_form and diff <= LIMIT
            print("   %-8s %s, mean difference %.2f (at most %.0f), %s" %
                  (name, r.stdout.strip(), diff, LIMIT, "pass" if ok else "FAIL"))
            fails += not ok
        r = subprocess.run([exe, "fuzz", "3000", "1"] + files, capture_output=True, text=True)
        print(r.stdout.rstrip())
        if r.returncode:
            print("!! the broken scans: " + r.stderr.strip()[-2000:])
            fails += 1
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
