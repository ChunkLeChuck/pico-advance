/* Pico Advance: the GBA screen's colour in 24 bits (pa_cc.c) */
#ifndef PA_CC_H
#define PA_CC_H

/* The Screen row's choices (ayaneo_get_color_correct), as saved in settings.bin and the games'
 * .scr files. 2 (Micro) and 3 (DS Lite) are gone: a measurement showed Micro next to the GBA and
 * the DS Lite the same as the SP, so a saved 2 reads as the GBA, a 3 as the SP. */
enum { PA_SCREEN_SP = 0, PA_SCREEN_GBA = 1, PA_SCREEN_NONE = 4 };

/* a saved value as one of the three; anything else is the SP */
static inline int pa_screen_norm(int v)
{
	return v == PA_SCREEN_GBA || v == 2 ? PA_SCREEN_GBA : v == PA_SCREEN_NONE ? PA_SCREEN_NONE : PA_SCREEN_SP;
}

/* the Screen row's next choice (dir < 0: the one before): SP, GBA, None, SP .. */
static inline int pa_screen_step(int v, int dir)
{
	v = pa_screen_norm(v);
	if (dir < 0) return v == PA_SCREEN_SP ? PA_SCREEN_NONE : v == PA_SCREEN_GBA ? PA_SCREEN_SP : PA_SCREEN_GBA;
	return v == PA_SCREEN_SP ? PA_SCREEN_GBA : v == PA_SCREEN_GBA ? PA_SCREEN_NONE : PA_SCREEN_SP;
}

/* The table of the profile in use: 32768 ARGB8888 entries, or 0 when it cannot be built. */
const unsigned int *pa_cc_lut(void);

/* A pixel of the core's RGB565 frame as the table index r5 << 10 | g5 << 5 | b5. */
static inline unsigned pa_cc_index(unsigned v)
{
	return ((v >> 1) & 0x7FE0u) | (v & 0x1Fu);
}

#endif
