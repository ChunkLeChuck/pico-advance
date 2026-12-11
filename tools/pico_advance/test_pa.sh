#!/bin/bash
# Pico Advance's tests, run by .github/workflows/pico-advance.yml (and on any Linux PC) from anywhere:
#   1. emu/gba/pa_cc_lut.c holds the tables tools/pico_advance/gen_cc_lut.py makes now;
#   2. its tables match ref_cc.py, the shaders written out by hand in 64 bit float;
#   3. emu/gba/pa_cc.c (host build, zlib): the ARGB table of each profile, and the index from RGB565;
#   4. pa_prescale_row_neon (32 bit ARM, qemu) against a plain C model;
#   5. emu/gba/pa_shelf.h, the cart shelf's motion (host build);
#   6. emu/gba/pico_input.c, the buttons and the hotkeys (upstream's host test);
#   7. emu/gba/pa_lcd.c, the GBA screen's grid and ghosting (host build);
#   8. make_labels.py offline: the label bytes, the names of zipped games, the cart shells;
#   9. emu/gba/gba_boxart.c: a label's cart shell (host build);
#  10. emu/gba/pico_drive.c, the USB drive's SCSI commands (host build);
#  11. emu/gba/pico_labels.c, the console's cart labels: its lists, its WebP decoder on broken scans,
#      its labels against make_labels.py's (host build, the sanitizers on).
# Every check of 2-5 and 7-11 runs a second time broken on purpose, and that run must fail.
# Needs python3-numpy, python3-pil, gcc, zlib1g-dev, gcc-arm-linux-gnueabihf, qemu-user.
set -u
cd "$(dirname "$0")/../.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail=0

pass() { if "$@"; then echo "   pass"; else echo "!! FAILED: $*"; fail=1; fi; }
control() { if "$@" > "$T/control.log" 2>&1; then echo "!! the negative control passed: $*"; fail=1; else echo "   negative control failed, as it must"; fi; }

echo ">> 1. the generated tables are current"
python3 tools/pico_advance/gen_cc_lut.py "$T/pa_cc_lut.c" > /dev/null
pass python3 tools/pico_advance/ref_cc.py emu/gba/pa_cc_lut.c --same-as "$T/pa_cc_lut.c"

echo ">> 2. the tables against the hand-written reference"
pass python3 tools/pico_advance/ref_cc.py emu/gba/pa_cc_lut.c --max-off-by-one 16
control python3 tools/pico_advance/ref_cc.py emu/gba/pa_cc_lut.c --transpose

echo ">> 3. pa_cc.c on the host"
if gcc -O2 -Wall -Wextra -o "$T/host" tools/pico_advance/test_pa_host.c emu/gba/pa_cc.c emu/gba/pa_cc_lut.c -lz; then
	pass "$T/host"
	control env PA_BREAK=1 "$T/host"
else
	echo "!! FAILED: the host test does not build"; fail=1
fi

echo ">> 4. pa_prescale_row_neon on 32 bit ARM (qemu)"
if arm-linux-gnueabihf-gcc -O2 -static -march=armv7-a -mfpu=neon -mfloat-abi=hard -o "$T/neon" \
	tools/pico_advance/test_pa_neon.c; then
	pass qemu-arm "$T/neon"
	control env PA_BREAK=1 qemu-arm "$T/neon"
else
	echo "!! FAILED: the NEON test does not build"; fail=1
fi

echo ">> 5. the cart shelf's motion (pa_shelf.h) on the host"
if gcc -O2 -Wall -Wextra -o "$T/shelf" tools/pico_advance/test_pa_shelf.c -lm; then
	pass "$T/shelf"
	control env PA_BREAK=1 "$T/shelf"
else
	echo "!! FAILED: the shelf test does not build"; fail=1
fi

echo ">> 6. the buttons and hotkeys (emu/gba/pico_input_test.sh, upstream's, with the sanitizers)"
pass bash emu/gba/pico_input_test.sh

echo ">> 7. the GBA screen's grid and ghosting (pa_lcd.c) on the host"
if gcc -O2 -Wall -Wextra -o "$T/lcd" tools/pico_advance/test_pa_lcd.c emu/gba/pa_lcd.c emu/gba/pa_cc_lut.c -lm; then
	pass "$T/lcd"
	control env PA_BREAK=1 "$T/lcd"
else
	echo "!! FAILED: the grid and ghosting test does not build"; fail=1
fi

echo ">> 8. the cart labels (make_labels.py) offline"
pass python3 tools/pico_advance/test_labels.py
control env PA_BREAK=1 python3 tools/pico_advance/test_labels.py
control env PA_BREAK=copy python3 tools/pico_advance/test_labels.py
control env PA_BREAK=shell python3 tools/pico_advance/test_labels.py
control env PA_BREAK=patched python3 tools/pico_advance/test_labels.py
control env PA_BREAK=serial python3 tools/pico_advance/test_labels.py

echo ">> 9. a label's cart shell (emu/gba/gba_boxart.c)"
if gcc -O2 -Wall -Wextra -Iemu/gba -o "$T/art" emu/gba/gba_boxart_test.c emu/gba/gba_boxart.c; then
	pass "$T/art"
	control env PA_BREAK=1 "$T/art"
else
	echo "!! FAILED: the label test does not build"; fail=1
fi

echo ">> 10. the USB drive's SCSI commands (emu/gba/pico_drive_test.sh, with the sanitizers)"
pass bash emu/gba/pico_drive_test.sh
control env PA_BREAK=1 bash emu/gba/pico_drive_test.sh

echo ">> 11. the console's cart labels (emu/gba/pico_labels.c, with the sanitizers)"
if gcc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -o "$T/labels" \
	tools/pico_advance/test_pa_labels.c; then
	pass "$T/labels" self
	control env PA_BREAK=1 "$T/labels" self
	pass python3 tools/pico_advance/test_console_labels.py "$T/labels"
	control env PA_BREAK=1 python3 tools/pico_advance/test_console_labels.py "$T/labels"
else
	echo "!! FAILED: the console's label test does not build"; fail=1
fi

[ $fail = 0 ] && echo ">> all Pico Advance tests passed" || echo "!! Pico Advance tests FAILED"
exit $fail
