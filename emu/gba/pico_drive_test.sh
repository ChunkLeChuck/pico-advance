#!/bin/bash
# pico_drive_test.sh - pico_drive.c's SCSI side on the PC (pico_drive_test.c), with the address and
# undefined behaviour checkers
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
gcc -O1 -g -Wall -Wextra -fsanitize=address,undefined -DPICO_DRIVE_TEST -I"$DIR" \
	-o "$TMP/t" "$DIR/pico_drive_test.c" "$DIR/pico_drive.c"
"$TMP/t"
