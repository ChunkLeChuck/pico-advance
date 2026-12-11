/*
 * pico_labels.h - Pico Advance: a cart label for each new game, made on the console after the USB
 * drive (pico_labels.c). The parts above PICO_LABELS_TEST run in the desk test too.
 */
#ifndef PICO_LABELS_H
#define PICO_LABELS_H

#include <stdint.h>

#define PL_LW		352	/* the label on a full-size cart (tools/pico_advance/make_labels.py) */
#define PL_LH		181
#define PL_ART_BYTES	(12u + PL_LW * PL_LH * 2u + 8u)	/* header, RGB565 pixels, the shell's trailer */
#define PL_WEBP_MAX	(256u << 10)	/* the guard: a scan at most this long ... */
#define PL_WEBP_SIDE	1024		/* ... this wide and high ... */
#define PL_WEBP_PIXELS	(1u << 19)	/* ... and this many pixels (slot's scans: 600 x 310 at most) */
#define PL_DEC_CAP	(8u << 20)	/* the decoder's memory: 7.4 MB for the most pixels with alpha */

/* the shell of a game code (the ROM header's 4 bytes at 0xAC): tools/pico_advance/cart_shells.py */
int pl_shell(const unsigned char *code);
/* a lossy WebP ("VP8 ", or "VP8X" with ALPH) into RGB24 over black in arena (cap bytes): 0 and
 * *rgb, *w, *h, or -1 */
extern unsigned int pl_webp_peak;
int pl_webp(const unsigned char *b, unsigned int n, unsigned char *arena, unsigned int cap,
	    unsigned char **rgb, int *w, int *h);
/* an RGB24 picture cut to fill the label, dithered to RGB565, as a .ART with the shell's trailer:
 * PL_ART_BYTES into out. work: at least PL_LW * h * 3 bytes. 0, or -1 */
int pl_label(const unsigned char *rgb, int w, int h, int shell, unsigned char *out,
	     unsigned char *work, unsigned int workcap);

/* the lists a game's label is found by: slot's index (GBA label scans by CRC, and the CRCs of the
 * patched games and fan translations each entry lists) and libretro's serial list (a game code's
 * first cart with a scan) */
struct pl_alias { uint32_t crc; char key[60]; };
struct pl_code { char code[4]; uint32_t crc; };
struct pl_lists {
	uint32_t *main;			/* sorted */
	struct pl_alias *alias;		/* sorted by crc */
	struct pl_code *codes;		/* in the serial list's order */
	unsigned int nmain, nalias, ncode, cmain, calias, ccode;	/* counts, room */
};
/* slot's index.json: the main and alias lists (codes left empty). 0, or -1 when it is not an index */
int pl_lists_index(struct pl_lists *l, const char *json, unsigned int n);
/* libretro's serial list on top: the codes. 0, or -1 when it is not one */
int pl_lists_serials(struct pl_lists *l, const char *dat, unsigned int n);
/* the scan's path on the art server ("/GBA/support-texture/<key>.webp", escaped) for a game's CRC
 * and code: 1 found, 0 not */
int pl_lookup(const struct pl_lists *l, uint32_t crc, const unsigned char *code, char *path, unsigned int cap);

#ifndef PICO_LABELS_TEST
#include "fat_ro.h"
#include "sd_fat.h"
/* the USB drive ended (gba_driver.c): the games are looked over at the shelf */
void pico_labels_drive_end(fat_vol *v);
/* the shelf, every frame (may_run 0: held, as under a Link screen). 1 when a cart has a new label
 * or the count moved (draw again) */
int  pico_labels_tick(fat_vol *v, const gba_rom_entry *roms, int nrom, int may_run);
/* the shelf left (a game, the USB drive): the network work stops, Wi-Fi as it was */
void pico_labels_leave(void);
/* 1 while labels are being made: *done of *total */
int  pico_labels_progress(int *done, int *total);
#endif

#endif
