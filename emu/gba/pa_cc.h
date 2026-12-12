/* Pico Advance: the GBA screen's colour in 24 bits (pa_cc.c) */
#ifndef PA_CC_H
#define PA_CC_H

/* The Screen row's choices (ayaneo_get_color_correct; the saved values, so the order stays) */
enum { PA_SCREEN_SP, PA_SCREEN_GBA, PA_SCREEN_MICRO, PA_SCREEN_DSLITE, PA_SCREEN_NONE, PA_SCREENS };

/* The table of the profile in use: 32768 ARGB8888 entries, or 0 when it cannot be built. */
const unsigned int *pa_cc_lut(void);

/* A pixel of the core's RGB565 frame as the table index r5 << 10 | g5 << 5 | b5. */
static inline unsigned pa_cc_index(unsigned v)
{
	return ((v >> 1) & 0x7FE0u) | (v & 0x1Fu);
}

#endif
