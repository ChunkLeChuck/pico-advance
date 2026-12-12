#!/usr/bin/env python3
"""An independent reference for emu/gba/pa_cc_lut.c (test_pa.sh): Pokefan531's four shaders written out
by hand, row by row, in 64 bit float, from the shader text (columns of the mat4 = input channels):

  sp101-color.slang, SP1_sRGB, lum 0.935
    R' = 0.96   R + 0.11 G - 0.07   B
    G' = 0.0325 R + 0.89 G + 0.0775 B
    B' = 0.001  R - 0.03 G + 1.029  B
  gba-color.slang, GBA_sRGB, lum 0.91
    R' = 0.905  R + 0.195 G - 0.10 B
    G' = 0.10   R + 0.65  G + 0.25 B
    B' = 0.1575 R + 0.1425 G + 0.70 B
  gbMicro-color.slang, GBM_sRGB, lum 0.90
    R' = 0.8025 R + 0.31   G - 0.1125 B
    G' = 0.10   R + 0.6875 G + 0.2125 B
    B' = 0.1225 R + 0.1125 G + 0.765  B
  dslite-color.slang, DSL_sRGB, lum 0.935
    R' = 0.93  R + 0.14 G - 0.07  B
    G' = 0.025 R + 0.90 G + 0.075 B
    B' = 0.008 R - 0.03 G + 1.022 B

Compares every entry of the generated tables with it. The generator's numpy pow and Python's pow
may differ in the last bit and so round a value that sits on a .5 boundary apart, so a difference
of 1 is counted and allowed up to --max-off-by-one entries; any larger difference fails.
--transpose uses each matrix the wrong way round, for the negative control (must fail).
--same-as OTHER.c only checks that both files hold the same tables once inflated (the deflated
bytes may differ between zlib versions), and the same ghosting tables (pa_lin20, pa_mid20).

usage: python3 ref_cc.py emu/gba/pa_cc_lut.c [--transpose] [--max-off-by-one N] [--same-as OTHER.c]
"""
import re
import sys
import zlib

ROWS = {
    "sp101": (((0.96, 0.11, -0.07), (0.0325, 0.89, 0.0775), (0.001, -0.03, 1.029)), 0.935),
    "agb001": (((0.905, 0.195, -0.10), (0.10, 0.65, 0.25), (0.1575, 0.1425, 0.70)), 0.91),
    "oxy001": (((0.8025, 0.31, -0.1125), (0.10, 0.6875, 0.2125), (0.1225, 0.1125, 0.765)), 0.90),
    "dslite": (((0.93, 0.14, -0.07), (0.025, 0.90, 0.075), (0.008, -0.03, 1.022)), 0.935),
}


def ref(rows, lum, c):
    lin = [(((v << 3) | (v >> 2)) / 255.0) ** 2.2 for v in ((c >> 10) & 31, (c >> 5) & 31, c & 31)]
    out = []
    for row in rows:
        x = (row[0] * lin[0] + row[1] * lin[1] + row[2] * lin[2]) * lum
        x = min(max(x, 0.0), 1.0) ** (1 / 2.2)
        out.append(int(x * 255.0 + 0.5))
    return out


def tables(path):
    text = open(path).read()
    got = {}
    for name in ROWS:
        body = re.search(r"pa_cc_%s_z\[\d+\] = \{(.*?)\};" % name, text, re.S).group(1)
        z = bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2})", body))
        d = zlib.decompressobj(-15)
        raw = d.decompress(z) + d.flush()
        assert len(raw) == 3 * 32768, (name, len(raw))
        got[name] = raw
    return got


def words(path):
    """the ghosting's linear light tables (pa_lin20, pa_mid20), as lists"""
    text = open(path).read()
    return [[int(w) for w in re.findall(r"\d+", re.search(r"%s\[\d+\] = \{(.*?)\};" % name, text, re.S).group(1))]
            for name in ("pa_lin20", "pa_mid20")]


def main():
    path = sys.argv[1]
    if "--same-as" in sys.argv:
        other = sys.argv[sys.argv.index("--same-as") + 1]
        same = tables(path) == tables(other) and words(path) == words(other)
        print("the same tables" if same else "the tables differ")
        sys.exit(0 if same else 1)
    transpose = "--transpose" in sys.argv
    max_off = 64
    if "--max-off-by-one" in sys.argv:
        max_off = int(sys.argv[sys.argv.index("--max-off-by-one") + 1])
    bad = 0
    for name, raw in tables(path).items():
        rows, lum = ROWS[name]
        if transpose:
            rows = tuple(zip(*rows))
        off1 = worse = 0
        for c in range(32768):
            want = ref(rows, lum, c)
            for ch in range(3):
                d = abs(raw[ch * 32768 + c] - want[ch])
                if d == 1:
                    off1 += 1
                elif d > 1:
                    worse += 1
        ok = worse == 0 and off1 <= max_off
        print(f"{name}: {worse} entries off by 2 or more, {off1} off by 1 -> {'ok' if ok else 'FAIL'}")
        bad += not ok
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
