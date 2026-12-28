#!/bin/bash
# Build Pico Advance's SD card template in out/sdcard: boot.cfg, the cores (build_sdcard.py), the
# shelf's packs, the trusted roots and the Wi-Fi and Bluetooth firmware. Run from the LK tree root
# by build_konkr_kpa.sh.
#
# armGBA is a git submodule (cores/armGBA-pico, its upstream emulator as a submodule + the Pico
# patches and glue). A checkout that is missing is fetched (with its upstream); one that differs
# from the commit this tree pins is built as it is, with a note. It is built with its build.sh and
# this tree's own patch to it (cores/armGBA-pico.patch) whenever its blob is missing, its commit or
# the patch changed since the last build or its tree has local changes, so the template never carries
# a stale blob. CORE_REPOS=<dir> takes it from another checkout (core development).
set -e
ROOT="$(pwd)"
mkdir -p out

echo ">> Building the SD card template (out/sdcard)"
CORE_ARGS=()
name=armgba-pico; dir=armGBA-pico
if [ -n "$CORE_REPOS" ]; then
	repo="$CORE_REPOS/$dir"
else
	repo="$ROOT/cores/$dir"
	if [ ! -x "$repo/build.sh" ]; then
		echo "   fetching cores/$dir"
		git -C "$ROOT" submodule update --init --recursive -- "cores/$dir" ||
			{ echo "!! cores/$dir could not be fetched" >&2; }
	else
		pinned=$(git -C "$ROOT" ls-tree HEAD "cores/$dir" | awk '{print $3}')
		have=$(git -C "$repo" rev-parse HEAD 2>/dev/null)
		[ -n "$pinned" ] && [ "$pinned" != "$have" ] &&
			echo "   note: cores/$dir is at ${have:0:7}, this tree pins ${pinned:0:7} (git submodule update --recursive to follow)"
		[ -e "$repo/upstream/.git" ] ||
			git -C "$repo" submodule update --init --recursive >/dev/null 2>&1 || true
	fi
fi
blob="$repo/out/$name.blob"
if [ -x "$repo/build.sh" ]; then
	patch="$ROOT/cores/$dir.patch"
	head="$(git -C "$repo" rev-parse HEAD 2>/dev/null) $(sha256sum < "$patch")"
	dirty=$(git -C "$repo" status --porcelain --ignore-submodules=none 2>/dev/null | head -1)
	stamp="$repo/out/.built-commit"
	if [ ! -f "$blob" ] || [ -n "$dirty" ] || [ "$(cat "$stamp" 2>/dev/null)" != "$head" ]; then
		echo "   building $name (${head:0:7}${dirty:+, local changes})"
		# (from out/: build.sh skips a patch whose path has a space in it, without a word)
		if (cd "$repo" && mkdir -p out && cp "$patch" out/ && EXTRA_PATCHES="out/$dir.patch" ./build.sh >/dev/null 2>&1); then
			[ -z "$dirty" ] && echo "$head" > "$stamp" || rm -f "$stamp"
		else
			echo "!! $name: build.sh failed (run it in $repo to see why)" >&2
			rm -f "$blob" "$stamp"
		fi
	fi
fi
if [ -f "$blob" ]; then
	CORE_ARGS+=(--core "$name=$blob")
else
	echo "!! $name: no $blob (core left off the card template)" >&2
fi
# RetroAchievements (cores/ra-pico): in this tree, not a submodule; built from its sources each time
# (libretro.h comes from cores/armNES-pico, fetched for this file only)
if [ -z "$CORE_REPOS" ] && [ ! -d "$ROOT/cores/armNES-pico/upstream/armulators" ]; then
	echo "   fetching cores/armNES-pico (libretro.h for ra-pico)"
	git -C "$ROOT" submodule update --init --recursive -- cores/armNES-pico ||
		echo "!! cores/armNES-pico could not be fetched" >&2
fi
if (cd "$ROOT/cores/ra-pico" && ./build.sh >/dev/null 2>&1); then
	CORE_ARGS+=(--core "ra-pico=$ROOT/cores/ra-pico/out/ra-pico.blob")
else
	echo "!! ra-pico: build.sh failed (run it in cores/ra-pico to see why)" >&2
fi
python3 tools/ayaneo/gba/build_sdcard.py out/sdcard "${CORE_ARGS[@]}"

# HTTPS's trusted roots (pico_tls): this PC's root bundle as DER. The LK keeps at most 128 KB of
# them (WF_ROOTS_AREA_LEN) and trusts none from a file cut short, so a bundle that has grown past
# that stops the template here instead of shipping a card that trusts nothing.
ROOTS_SRC=${ROOTS_SRC:-/etc/ssl/certs/ca-certificates.crt}
mkdir -p out/sdcard/bios/certs
python3 tools/ayaneo/pico_current/make_roots.py "$ROOTS_SRC" out/sdcard/bios/certs/roots.der
if [ "$(stat -c %s out/sdcard/bios/certs/roots.der)" -ge 131072 ]; then
	echo "!! roots.der is 128 KB or more: the LK would trust none of it" >&2
	exit 1
fi

# The Wi-Fi and Bluetooth chip's firmware (tools/release/connsys: the Konkr Pocket Advance's stock
# vendor firmware): the LK loads it from bios/connsys/. A set missing would ship a card on which
# Wi-Fi and Bluetooth do not start, so that stops the template here.
CONNSYS_SETS="2a_1"
mkdir -p out/sdcard/bios/connsys
for v in $CONNSYS_SETS; do
	for f in soc1_0_ram_mcu_${v}_hdr.bin soc1_0_ram_bt_${v}_hdr.bin soc1_0_ram_wifi_${v}_hdr.bin \
		 soc1_0_patch_mcu_${v}_hdr.bin WIFI_RAM_CODE_soc1_0_${v}.bin; do
		[ -f "tools/release/connsys/$f" ] || { echo "!! tools/release/connsys/$f is missing" >&2; exit 1; }
		cp "tools/release/connsys/$f" out/sdcard/bios/connsys/
	done
done
(cd tools/release/connsys && sha256sum -c --quiet SHA256SUMS) || { echo "!! the connsys firmware does not match SHA256SUMS" >&2; exit 1; }

# The shelf's packs for the KPA's 960x640 screen (tools/ayaneo/pico_current), with the cart shelf's
# art and sounds from slot (tools/pico_advance/slot) and their licence. No theme list: one look.
echo ">> Building the shelf's packs"
python3 tools/ayaneo/pico_current/build_pack.py 960x640 out/sdcard/gammaos/current-960x640.pack \
	--igm out/sdcard/gammaos/current-igm-960x640.pack --slot tools/pico_advance/slot || exit 1
mkdir -p out/sdcard/licences/slot
cp tools/pico_advance/slot/COPYING tools/pico_advance/slot/README.md out/sdcard/licences/slot/ || exit 1
# Game names in any script: the glyphs past the menu fonts' own, drawn once at a master size that the
# LK scales to each font that shows names (tools/ayaneo/pico_current/build_names.py)
echo ">> Building the names glyph pack"
python3 tools/ayaneo/pico_current/build_names.py out/sdcard/gammaos/names.pack || exit 1
