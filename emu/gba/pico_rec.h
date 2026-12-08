/*
 * pico_rec.h - the screen recorder for the project page's clips (pico_rec.c), built only with
 * PICO_REC=yes (never in a release). Without it the hooks are empty and cost nothing.
 */
#ifndef PICO_REC_H
#define PICO_REC_H

#if defined(PICO_REC)
#include "fat_ro.h"
extern volatile int g_rec_on;
/* the game: where pa_prescale puts the frame's sw x sh colours (32 bit, after the colour profile
 * and the ghosting), NULL when not recording; then the scale and the LCD factors it drew with,
 * and where the picture goes on the screen (x, y, w, h) */
unsigned int *pico_rec_game_rows(unsigned sw, unsigned sh);
void pico_rec_game_done(unsigned ph, unsigned pv, int turned, const unsigned short (*mask)[8][3],
			const int rect[4]);
/* the shelf, a menu or a transition as shown: w x h, 32 bit */
void pico_rec_canvas(const unsigned int *src, unsigned w, unsigned h, unsigned pitch);
/* the in-game layer: its w x h picture (premultiplied or not), columns x0..x1 shown; or gone */
void pico_rec_overlay(const unsigned int *src, unsigned w, unsigned h, unsigned pitch, unsigned x0,
		      unsigned x1, int premul);
void pico_rec_overlay_off(void);
/* the memory to record into (ayaneo_rewind.c), and the boot flag on the card (gba_driver.c) */
void pico_rec_region(void *base, unsigned size);
void pico_rec_boot(fat_vol *v);
/* oem rec */
void pico_rec_start(void);
void pico_rec_stop(void);
int pico_rec_arm_boot(fat_vol *v);
void pico_rec_report(void (*line)(const char *));
const void *pico_rec_bytes(unsigned off, unsigned len);
#else
#define pico_rec_game_rows(sw, sh)	((unsigned int *)0)
#define pico_rec_game_done(ph, pv, t, m, r)	do { } while (0)
#define pico_rec_canvas(s, w, h, p)	do { } while (0)
#define pico_rec_overlay(s, w, h, p, a, b, m)	do { } while (0)
#define pico_rec_overlay_off()		do { } while (0)
#endif

#endif
