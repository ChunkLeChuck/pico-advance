/* pure-advance: the GBA screen's grid and ghosting, after endrift's AGB-001 and AGS-001 shaders
 * (mGBA res/shaders/agb001.shader and ags001.shader, MPL 2.0), the original GBA and the GBA SP.
 *
 * The grid. endrift draws each GBA pixel as three colour stripes, blue, green and red from the left,
 * each letting through its own colour and a fifth of the other two, and a darker last row (0.8 on
 * the GBA, 0.9 on the SP). His stripes are one screen pixel each (3 x 4 screen pixels a GBA pixel,
 * then scaled to the screen); on the KPA a GBA pixel is 4 x 4 screen pixels, so each stripe is 4/3
 * of a screen pixel wide here, and a screen pixel shows the light of the stripes it covers, added
 * in linear light (gamma 2.2, the colour table's) and by the part of it each covers:
 *   column 0: blue                   (0.2, 0.2, 1)
 *   column 1: 1/3 blue + 2/3 green   (0.2, 0.837, 0.623)
 *   column 2: 2/3 green + 1/3 red    (0.623, 0.837, 0.2)
 *   column 3: red                    (1, 0.2, 0.2)
 * (e.g. column 1's green: (1/3 x 0.2^2.2 + 2/3 x 1)^(1/2.2) = 0.837). The factors multiply the
 * colour table's 8 bit values, so they dim in linear light exactly as the stripes do. His own
 * colour curves are left out: the colour is Pokefan531's measured profiles (pa_cc.c).
 *
 * The ghosting. mGBA lays each new frame over the last one shown with the shader's alpha: half on
 * the GBA, 0.8 on the SP. Here the same, but in linear light (what an LCD's pixels let through
 * adds there), worked out once in 20 bit linear values into a table of each channel's next level
 * from its last and its new one: a trail fades as light does, a lookup a channel, and every pixel
 * comes to rest on exactly its colour (each step at least one level toward it). */
#include "pa_lcd.h"

extern const unsigned int pa_lin20[256];   /* pa_cc_lut.c: (v / 255)^2.2 in 1/2^20 */
extern const unsigned int pa_mid20[255];   /* the linear value between level n and n + 1 */
extern void *ayaneo_pacc_arena(unsigned int *size);

/* the screen pixel columns of a GBA pixel, from its left (R, G, B in 1/256), as worked out above */
static const unsigned short k_col[4][3] = {
	{  51,  51, 256 },
	{  51, 214, 159 },
	{ 159, 214,  51 },
	{ 256,  51,  51 },
};

void pa_grid_mask(int agb, int turn, unsigned ph, unsigned pv, unsigned short m[8][8][3])
{
	unsigned j, k, c;
	for (j = 0; j < 8u; j++)
		for (k = 0; k < 8u; k++)
			for (c = 0; c < 3u; c++) m[j][k][c] = 256u;
	if (ph != 4u || pv != 4u) return;
	for (j = 0; j < 4u; j++)
		for (k = 0; k < 4u; k++) {
			/* the GBA pixel's column (gx, from its left) and row (gy, from its top) this one shows:
			 * clockwise the frame's rows are the game's columns and its columns the game's rows
			 * from the bottom; counter clockwise the columns from the right and the rows from the top */
			unsigned gx = turn == 1 ? j : turn == 2 ? 3u - j : k;
			unsigned gy = turn == 1 ? 3u - k : turn == 2 ? k : j;
			unsigned row = gy == 3u ? (agb ? 205u : 230u) : 256u;	/* 0.8 / 0.9 */
			for (c = 0; c < 3u; c++) m[j][k][c] = (unsigned short)((k_col[gx][c] * row + 128u) >> 8);
		}
}

/* In the colour window, after the table (128 KB) and its planes (96 KB) of pa_cc.c: the last frame
 * shown (a word a pixel, 150 KB for the GBA's 38400, room for 49152), then a step table for each
 * share (64 KB each) */
#define PA_GHOST_OFF 0x40000u
#define PA_GHOST_TAB 0x70000u
#define PA_GHOST_END (PA_GHOST_TAB + 2u * 0x10000u)

static unsigned char *s_win;
static unsigned int s_have;

static int win_ok(void)
{
	if (!s_win) s_win = (unsigned char *)ayaneo_pacc_arena(&s_have);
	return s_win && s_have >= PA_GHOST_END;
}

unsigned int *pa_ghost_hist(unsigned n)
{
	if (!win_ok() || !n || n > (PA_GHOST_TAB - PA_GHOST_OFF) / 4u) return 0;
	return (unsigned int *)(s_win + PA_GHOST_OFF);
}

/* the level whose linear value is nearest to l (as the colour table rounds): the first level n
 * with l below the middle between n and n + 1, else 255 */
static unsigned level_of(unsigned l)
{
	unsigned lo = 0, hi = 255;
	while (lo < hi) {
		unsigned m = (lo + hi) >> 1;
		if (l < pa_mid20[m]) hi = m; else lo = m + 1;
	}
	return lo;
}

/* The step table for the share a: t[last level * 256 + new level] = the level shown, the share a
 * of the way in linear light (20 bit values), and at least one level toward the new one, so
 * every pixel arrives on exactly its colour. Made once for each share (two slots). */
static const unsigned char *step_table(unsigned a)
{
	static unsigned s_a[2];
	unsigned slot = a == PA_GHOST_SP, p, n;
	unsigned char *t;
	if (!win_ok()) return 0;
	t = s_win + PA_GHOST_TAB + slot * 0x10000u;
	if (s_a[slot] == a) return t;
	for (p = 0; p < 256u; p++)
		for (n = 0; n < 256u; n++) {
			unsigned l = pa_lin20[p], g = pa_lin20[n], v;
			if (g > l) l += ((g - l) * a + 255u) >> 8;
			else l -= ((l - g) * a + 255u) >> 8;
			v = level_of(l);
			if (v == p && p != n) v = n > p ? p + 1u : p - 1u;
			t[p * 256u + n] = (unsigned char)v;
		}
	s_a[slot] = a;
	return t;
}

void pa_ghost_row(unsigned int *row, unsigned n, unsigned int *h, unsigned a, int reset)
{
	const unsigned char *t = step_table(a);
	unsigned x;
	if (!t) return;
	for (x = 0; x < n; x++) {
		unsigned v = row[x] | 0xFF000000u, p = h[x];
		if (reset || p == v) {	/* settled (most of a still picture): the colour as it is */
			h[x] = v;
			continue;
		}
		v = 0xFF000000u | (unsigned)t[((p >> 8) & 0xFF00u) | ((v >> 16) & 0xFFu)] << 16 |
		    (unsigned)t[(p & 0xFF00u) | ((v >> 8) & 0xFFu)] << 8 | t[((p << 8) & 0xFF00u) | (v & 0xFFu)];
		row[x] = h[x] = v;
	}
}
