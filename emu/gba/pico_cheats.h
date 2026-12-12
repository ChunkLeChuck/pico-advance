/*
 * pico_cheats.h - cheat codes for every core, and the in-game menu's Cheats page.
 *
 * A game's cheats come from these places on the card:
 *   gammaos/cheats/<system>.gcd      the release's packs, made from libretro-database's cheat files
 *                                    (tools/cheats/build_cheats.py): found by the CRC-32 of the
 *                                    game's dump, or by its name for a dump no list has
 *   gammaos/cheats/<system>/<game>.cht   the player's own, in RetroArch's .cht form
 * Which of them are on is kept for each game in gammaos/cheats/<system>/<game>.on (their codes, a
 * line each), and they are put back on at the game's next start.
 *
 * The core decodes and runs the codes (its cheat_reset and cheat_add, in each core ABI). No cheats
 * in a netplay session: the other console's machine would not have them. While a cheat is on,
 * RetroAchievements waits (pico_ra.c): nothing unlocks, and its counts start again once every cheat
 * is off.
 */
#ifndef PICO_CHEATS_H
#define PICO_CHEATS_H

#include "fat_ro.h"

/* the core's two calls (0 for a core without them, or a session that may not have cheats) */
struct pico_cheat_core {
	void (*reset)(void);
	int  (*add)(const char *code);   /* 0 taken, negative not read */
};

/* Pico Advance has no cheats (pico_cheats.o is not built): none is ever on, the page never opens */
static inline void pico_cheats_game(fat_vol *v, int system, const char *game, const void *rom, unsigned size,
				    const struct pico_cheat_core *core)
	{ (void)v; (void)system; (void)game; (void)rom; (void)size; (void)core; }
static inline void pico_cheats_game_end(void) { }
static inline int  pico_cheats_on(void) { return 0; }
static inline int  pico_cheats_page(void) { return 0; }
static inline void pico_cheats_page_open(void) { }
static inline int  pico_cheats_choosing(void) { return 0; }
static inline int  pico_cheats_step_part(int dir) { (void)dir; return 0; }
static inline int  pico_cheats_rows(void) { return 0; }
static inline const char *pico_cheats_row_title(int i) { (void)i; return ""; }
static inline const char *pico_cheats_row_value(int i) { (void)i; return 0; }
static inline const char *pico_cheats_row_text(int i) { (void)i; return ""; }
static inline int  pico_cheats_row_head(int i) { (void)i; return 0; }
static inline int  pico_cheats_row_switch(int i) { (void)i; return -1; }
static inline int  pico_cheats_row_change(int i, int dir) { (void)i; (void)dir; return 0; }
static inline const char *pico_cheats_short(void) { return 0; }
static inline void pico_cheats_diag(char *out, int cap) { if (cap > 0) out[0] = 0; }
static inline void pico_cheats_debug(const char *arg) { (void)arg; }
static inline int  pico_cheats_debug_line(int i, char *buf, unsigned cap) { (void)i; (void)buf; (void)cap; return 0; }
static inline void pico_cheats_service(void) { }

#endif
