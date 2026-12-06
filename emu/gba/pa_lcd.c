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
 * adds there) and with 20 bit linear values, so a trail fades as light does and every pixel comes
 * to rest on exactly its colour (no level left behind by rounding). */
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

/* In the colour window after the table (128 KB) and its planes (96 KB) of pa_cc.c: 460 KB for the
 * GBA's 38400 pixels */
#define PA_GHOST_OFF 0x40000u

unsigned int *pa_ghost_hist(unsigned n)
{
	static unsigned char *s_win;
	static unsigned int s_have;
	if (!s_win) s_win = (unsigned char *)ayaneo_pacc_arena(&s_have);
	if (!s_win || !n || s_have <= PA_GHOST_OFF || n > (s_have - PA_GHOST_OFF) / 12u) return 0;
	return (unsigned int *)(s_win + PA_GHOST_OFF);
}

/* the level whose linear value is nearest (in its own 8 bit steps, as the table rounds) to l:
 * s_from[l >> 8] is the level of the bottom of l's 256 wide part, where the search starts */
static unsigned char s_from[4097];
static int s_from_ok;

static void from_build(void)
{
	unsigned b, n = 0;
	for (b = 0; b < 4097u; b++) {
		while (n < 255u && pa_mid20[n] <= (b << 8)) n++;
		s_from[b] = (unsigned char)n;
	}
	s_from_ok = 1;
}

static inline unsigned level_of(unsigned l)
{
	unsigned n = s_from[l >> 8];
	while (n < 255u && l >= pa_mid20[n]) n++;
	return n;
}

void pa_ghost_row(unsigned int *row, unsigned n, unsigned int *h, unsigned a, int reset)
{
	unsigned x, c;
	if (!s_from_ok) from_build();
	for (x = 0; x < n; x++, h += 3) {
		unsigned v = row[x], out = 0xFF000000u;
		for (c = 0; c < 3u; c++) {
			unsigned s = 16u - 8u * c, t = pa_lin20[(v >> s) & 0xFFu], l = h[c];
			if (reset || l == t) {	/* settled (most of a still picture): the colour as it is */
				h[c] = t;
				out |= v & (0xFFu << s);
				continue;
			}
			/* a step of at least one unit toward the new colour: it always arrives */
			if (t > l) l += ((t - l) * a + 255u) >> 8;
			else if (t < l) l -= ((l - t) * a + 255u) >> 8;
			h[c] = l;
			out |= level_of(l) << s;
		}
		row[x] = out;
	}
}
