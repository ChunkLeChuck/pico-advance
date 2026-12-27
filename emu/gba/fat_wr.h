/*
 * Minimal FAT16/FAT32 write support for save/state persistence (GBA-from-SD).
 * Read-only mount via fat_ro.c; attach a writer with fat_set_writer() first.
 *
 * Scope: create-or-replace a whole file in an existing directory, under any name (UTF-8;
 * a long one gets its long name entries), delete one, and make folders. That is all the
 * save/state flow needs (every file is rewritten in full each time). exFAT volumes are
 * handed to fat_exfat.c.
 */
#ifndef FAT_WR_H
#define FAT_WR_H

#include "fat_ro.h"

/* Create <name> (case-insensitive) in directory <dirpath>, replacing it if it already
 * exists, with `len` bytes from `buf`; none (len 0): the file is removed. Allocates a
 * fresh cluster chain, writes the data, then the directory entry, and only then removes
 * the old entry and frees its chain: a power cut or a card pulled out in between leaves
 * the old file or the new one. Returns 0 on success, FAT_FULL when the card has no room for
 * the data, another negative number on error (no writer / dir missing / a card command failed /
 * a file of the console's own that could not be read before and can be now: fat_note in
 * fat_ro.h). */
#define FAT_FULL (-4)
int fat_wr_put(fat_vol *v, const char *dirpath, const char *name,
	       const void *buf, uint32_t len);

/* mkdir -p for an absolute path of 8.3 component names (e.g. "/saves/gba").
 * Idempotent: existing components are descended into, missing ones created with
 * proper "." / ".." entries. Lets the save path work on a card that only has
 * roms/gba, without silently dropping saves. Returns 0 on success, negative on
 * error (no writer / disk full / a component name is not 8.3). */
int fat_wr_mkpath(fat_vol *v, const char *path);

/* Delete the file <name> in <dirpath> whose data starts at cluster <first_clus> (both as
 * fat_readdir reported them), freeing its clusters; another file of that name is left alone.
 * A folder can go the same way once it is empty (the caller checks: what is in it would be
 * lost). FAT16/32 and exFAT. Returns 0 on success (also when it was not there), negative on
 * error. */
int fat_wr_delete(fat_vol *v, const char *dirpath, const char *name, uint32_t first_clus);

/* Held (1) no change to the card is halfway or can start, until released (0): Pico Advance's USB
 * drive gives the card to a computer this way (gba_sd_pc_owns). */
void fat_wr_hold(int on);

#endif
