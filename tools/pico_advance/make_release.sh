#!/bin/bash
# Pack the Pico Advance release from what ./build_konkr_kpa.sh made (out/lk_a_kpa_signed.img and the
# card template out/sdcard). Run from the tree root after that build; CI runs it on every push.
#
#   tools/pico_advance/make_release.sh [version]     (default: the VERSION file's)
#
# Output in out/release/:
#   pico-advance-<version>-flash.zip    the Pico Advance LK for lk_a, the stock LK to go back, SP Flash
#                                       Tool v5 and flash.bat, which runs it (README.txt says how)
#   pico-advance-<version>-sdcard.zip   the microSD card's files, with the licences
#   SHA256SUMS
# The zips have sorted entries and fixed times (det_zip.py): they differ only where the files do.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
VER="${1:-$(head -1 VERSION 2>/dev/null)}"
[ -n "$VER" ] || { echo "!! no version: VERSION is missing and none was given" >&2; exit 1; }
STOCK=tools/konkr/stock
SCATTER=MT6785_Android_scatter.txt
PRELOADER=preloader_k85v1_64.bin
R=out/release
F=$R/files/pico-advance-$VER-flash
S=$R/files/pico-advance-$VER-sdcard
COMMIT=$(git rev-parse --short HEAD 2>/dev/null || echo unknown)
# SP Flash Tool v5.1924 as MediaTek ships it, from GammaOS Pico's tools zip (checked by its SHA-256)
SPFT_URL=https://github.com/TheGammaSqueeze/GammaOSPico/releases/download/v1.2.0/gammaos-pico-kpa-windows-tools.zip
SPFT_SHA=97125755bd6a48b2dcae036c22c19f93e03898ef689f28783910ff39e42def95
SPFT_ZIP=out/gammaos-pico-kpa-windows-tools.zip
SPFT_DIR="SP Flash Tool v5.1924"

[ -f out/lk_a_kpa_signed.img ] || { echo "!! no out/lk_a_kpa_signed.img: run ./build_konkr_kpa.sh first" >&2; exit 1; }
for f in gammaos/current-960x640.pack gammaos/current-igm-960x640.pack \
	 gammaos/names.pack cores/armgba-pico.blob; do
	[ -s "out/sdcard/$f" ] || { echo "!! the card template has no $f" >&2; exit 1; }
done
(cd "$STOCK" && sha256sum -c --quiet SHA256SUMS) || { echo "!! $STOCK does not match its SHA256SUMS" >&2; exit 1; }
[ -f "$SPFT_ZIP" ] || curl -fsSL -o "$SPFT_ZIP" "$SPFT_URL"
echo "$SPFT_SHA  $SPFT_ZIP" | sha256sum -c --quiet || { echo "!! $SPFT_ZIP is not the pinned tools zip" >&2; exit 1; }

rm -rf "$R"
mkdir -p "$F/pico-advance" "$F/stock" "$S"

echo ">> flash package"
# each folder: its LK, the preloader (read by SP Flash Tool to connect, never written) and a scatter
# that ticks lk_a and lk_b, both bootloader slots: the console starts the one marked active, and a
# KONKR update can have left that on B
cp out/lk_a_kpa_signed.img "$F/pico-advance/lk_pico_advance.img"
cp "$STOCK/lk.img" "$F/stock/lk_stock.img"
for which in pico-advance stock; do
	img=lk_pico_advance.img
	[ $which = stock ] && img=lk_stock.img
	cp "$STOCK/$PRELOADER" "$F/$which/"
	python3 tools/release/lk_scatter.py "$STOCK/$SCATTER" "$F/$which/$SCATTER" $img lk_a lk_b
	# both ticked with this LK, nothing else
	t=$(grep -c 'is_download: true' "$F/$which/$SCATTER")
	l=$(grep -c "file_name: $img" "$F/$which/$SCATTER")
	[ "$t" = "$l" ] && [ "$l" -ge 2 ] || { echo "!! $which scatter: $t ticked, $l with $img" >&2; exit 1; }
done
sed "s/@VERSION@/$VER/; s/@COMMIT@/$COMMIT/" tools/pico_advance/README_flash.txt > "$F/README.txt"
sed "s/@VERSION@/$VER/; s/\r\$//; s/\$/\r/" tools/pico_advance/flash.bat > "$F/flash.bat"   # cmd needs CRLF
T=$(mktemp -d)   # the zip's SP Flash Tool folder, wherever it sits in it, beside flash.bat
python3 -m zipfile -e "$SPFT_ZIP" "$T"
ft=$(find "$T" -name flash_tool.exe)
[ "$(echo "$ft" | wc -l)" = 1 ] && [ -f "$(dirname "$ft")/MTK_AllInOne_DA.bin" ] \
	|| { echo "!! the tools zip has no single SP Flash Tool folder" >&2; exit 1; }
cp -r "$(dirname "$ft")" "$F/$SPFT_DIR"
rm -rf "$T"
(cd "$F" && find . -type f ! -name SHA256SUMS -printf '%P\0' | sort -z | xargs -0 sha256sum > SHA256SUMS)

echo ">> card package"
cp -r out/sdcard/. "$S/"
# the LK on the card too, with its SHA-256 and LK_VER_TAG: the console installs it when it is newer than
# its own (emu/gba/pico_lk_update.c), so an update needs the card alone
cp out/lk_a_kpa_signed.img "$S/gammaos/lk.img"
[ "$(stat -c %s "$S/gammaos/lk.img")" = 2097152 ] || { echo "!! the LK is not 2 MB" >&2; exit 1; }
tag=$(grep -aoE 'k85v1_64_kpa-[0-9a-f]{7,12}-[0-9]{14}-[0-9]{14}' out/lk_a_kpa_signed.img | head -1)
[ -n "$tag" ] || { echo "!! no LK_VER_TAG in the LK" >&2; exit 1; }
printf '%s %s\n' "$(sha256sum out/lk_a_kpa_signed.img | cut -d' ' -f1)" "$tag" > "$S/gammaos/lk.sha256"
for core in armGBA-pico; do
	d="$S/licences/cores/$core"
	mkdir -p "$d"
	cp cores/$core/LICENSE "$d/LICENSE"
	[ -f cores/$core/THIRD_PARTY_NOTICES.md ] && cp cores/$core/THIRD_PARTY_NOTICES.md "$d/"
	printf 'Built from https://github.com/TheGammaSqueeze/%s at commit %s\nwith cores/%s.patch of https://github.com/ChunkLeChuck/pico-advance at commit %s.\n' \
		"$core" "$(git -C cores/$core rev-parse HEAD)" "$core" "$COMMIT" > "$d/SOURCE.txt"
done
d="$S/licences/cores/ra-pico"   # RetroAchievements: GammaOS's glue (GPL-2.0-or-later), rcheevos (MIT)
mkdir -p "$d"
cp cores/ra-pico/README.md "$d/README.md"
cp gcc/COPYING "$d/COPYING"
cp cores/ra-pico/rcheevos/LICENSE "$d/rcheevos-LICENSE"
printf 'Built from cores/ra-pico of https://github.com/ChunkLeChuck/pico-advance at commit %s.\n' "$COMMIT" > "$d/SOURCE.txt"
mkdir -p "$S/licences/simplewebp"   # the WebP decoder in the LK (the cart labels): its licence is the header's last comment
sed -n '/This software is available under BSD-3-Clause/,/\*\//p' emu/gba/simplewebp/simplewebp.h | sed '/^ \*\/$/d; s/^ \* \{0,1\}//' \
	> "$S/licences/simplewebp/LICENSE.txt"
grep -q 'Additional IP Rights Grant' "$S/licences/simplewebp/LICENSE.txt" || { echo "!! simplewebp's licence text not found" >&2; exit 1; }
cp emu/gba/simplewebp/README.md "$S/licences/simplewebp/README.md"
mkdir -p "$S/licences/connsys"   # the Wi-Fi chip's firmware: the chip maker's, unchanged
cp tools/release/connsys/README.md "$S/licences/connsys/README.md"
mkdir -p "$S/licences/fonts"   # the menu's fonts and the game names' glyphs are drawn from them
cp tools/ayaneo/pico_current/art/fonts/OFL.txt "$S/licences/fonts/Inter-OFL.txt"
cp tools/ayaneo/pico_current/art/fonts/OFL-Noto.txt "$S/licences/fonts/Noto-OFL.txt"
sed "s/@VERSION@/$VER/; s/@COMMIT@/$COMMIT/" tools/pico_advance/README_sdcard.txt > "$S/README.txt"

python3 tools/release/det_zip.py "$F" "$R/pico-advance-$VER-flash.zip"
python3 tools/release/det_zip.py "$S" "$R/pico-advance-$VER-sdcard.zip"
(cd "$R" && sha256sum pico-advance-$VER-flash.zip pico-advance-$VER-sdcard.zip > SHA256SUMS)
cat "$R/SHA256SUMS"
