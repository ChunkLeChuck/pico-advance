/* Pico Advance: the GBA screen's grid and ghosting (pa_lcd.c), after endrift's AGB-001 and AGS-001 */
#ifndef PA_LCD_H
#define PA_LCD_H

/* pa_prescale's filter values for the grid (after the LCD filters 0..5): the SP's or the GBA's */
#define PA_GRID_SP  6
#define PA_GRID_AGB 7

/* The grid as factors in 1/256 for each screen pixel of a GBA pixel, m[row][column][R, G, B], in the
 * frame as it is drawn: turn 0 upright, 1 turned a quarter clockwise, 2 counter clockwise (rot565).
 * Only at 4 x 4 screen pixels a GBA pixel; at any other scale every factor is 256 (no grid). */
void pa_grid_mask(int agb, int turn, unsigned ph, unsigned pv, unsigned short m[8][8][3]);

/* The share of the new frame in each shown frame, in 1/256 (mGBA's blend alpha): the GBA's, the SP's */
#define PA_GHOST_AGB 128u
#define PA_GHOST_SP  205u

/* The ghosting's memory for a frame of n pixels (the last frame shown, a word a pixel), or 0 when
 * there is none. */
unsigned int *pa_ghost_hist(unsigned n);

/* One row of the frame (ARGB8888, from the colour table) through the ghosting, in place: each
 * channel moves the share a of the way from what the pixel showed to the new colour, in linear
 * light, at least one level. h is the row's memory (n words); reset starts it from this row (the
 * row shows unchanged). */
void pa_ghost_row(unsigned int *row, unsigned n, unsigned int *h, unsigned a, int reset);

#endif
