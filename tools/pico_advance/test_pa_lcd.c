/* Host test of emu/gba/pa_lcd.c (test_pa.sh), against the model worked out here in double:
 *  1. the grid's factors: each screen pixel of a GBA pixel shows the light of endrift's three
 *     stripes (blue, green, red from the left, a fifth of the other colours) by the part of it each
 *     covers, in linear light; the last row 0.9 (SP) or 0.8 (GBA); no grid at any scale but 4 x 4;
 *  2. the grid turned: the frame rot565 makes, clockwise and counter clockwise, shows the same
 *     GBA pixel cell;
 *  3. the ghosting: every level comes back exactly; a step moves the share a of the way in linear
 *     light, for every last and new level within one level of the model, between the two and at
 *     least one level on; a pixel arrives on exactly its new colour and stays; a = 256 is no
 *     ghosting.
 * PA_BREAK=1 checks the clockwise frame against the counter clockwise turn: test 2 must fail. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../emu/gba/pa_lcd.h"

extern const unsigned int pa_lin20[256];

static unsigned int s_window[0x200000 / 4];
void *ayaneo_pacc_arena(unsigned int *size)
{
	*size = sizeof(s_window);
	return s_window;
}

static int bad;
#define CHECK(c, ...) do { if (!(c)) { if (bad++ < 12) { printf("   "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

/* the model: screen column gx (0..3) of a GBA pixel, channel c (0 R, 1 G, 2 B), in 1/256 */
static double col_model(int gx, int c)
{
	static const int stripe_ch[3] = { 2, 1, 0 };   /* blue, green, red from the left */
	double lin = 0;
	int s;
	for (s = 0; s < 3; s++) {
		double a = s * 4.0 / 3.0, b = (s + 1) * 4.0 / 3.0;
		double lo = a > gx ? a : gx, hi = b < gx + 1 ? b : gx + 1;
		double f = stripe_ch[s] == c ? 1.0 : 0.2;
		if (hi > lo) lin += (hi - lo) * pow(f, 2.2);
	}
	return pow(lin, 1 / 2.2) * 256.0;
}

static void test_grid(void)
{
	static unsigned short m0[8][8][3], m1[8][8][3], m2[8][8][3], m5[8][8][3];
	int agb, x, y, c, j, k;
	for (agb = 0; agb < 2; agb++) {
		double gap = agb ? 0.8 : 0.9;
		pa_grid_mask(agb, 0, 4, 4, m0);
		pa_grid_mask(agb, 1, 4, 4, m1);
		pa_grid_mask(agb, 2, 4, 4, m2);
		for (y = 0; y < 4; y++)
			for (x = 0; x < 4; x++)
				for (c = 0; c < 3; c++) {
					double want = col_model(x, c) * (y == 3 ? gap : 1.0);
					CHECK(fabs(m0[y][x][c] - want) <= 1.0, "grid %d: row %d column %d channel %d is %u, the model %.2f",
					      agb, y, x, c, m0[y][x][c], want);
					/* rot565 clockwise: dst[x][sh-1-y] = src[y][x]; counter clockwise: dst[sw-1-x][y] */
					if (getenv("PA_BREAK"))
						CHECK(m1[3 - x][y][c] == m0[y][x][c], "turned grid %d differs at %d,%d", agb, y, x);
					else
						CHECK(m1[x][3 - y][c] == m0[y][x][c], "clockwise grid %d differs at %d,%d", agb, y, x);
					CHECK(m2[3 - x][y][c] == m0[y][x][c], "counter clockwise grid %d differs at %d,%d", agb, y, x);
				}
		for (j = 0; j < 8; j++)
			for (k = 0; k < 8; k++)
				for (c = 0; c < 3; c++)
					CHECK((j < 4 && k < 4) || m0[j][k][c] == 256,"grid %d: %d,%d outside the cell is not 256", agb, j, k);
	}
	pa_grid_mask(0, 0, 5, 5, m5);
	for (j = 0; j < 8; j++)
		for (k = 0; k < 8; k++)
			for (c = 0; c < 3; c++) CHECK(m5[j][k][c] == 256, "a grid at 5 x 5");
	printf("   the grid (SP): column factors R,G,B: ");
	pa_grid_mask(0, 0, 4, 4, m0);
	for (x = 0; x < 4; x++) printf("(%u,%u,%u) ", m0[0][x][0], m0[0][x][1], m0[0][x][2]);
	printf("\n");
}

static unsigned grey(unsigned v) { return 0xFF000000u | v << 16 | v << 8 | v; }
static unsigned level_model(double lin) { return (unsigned)floor(pow(lin, 1 / 2.2) * 255.0 + 0.5); }

static void test_ghost(void)
{
	static unsigned int row[256], h[256 * 3];
	unsigned v, f, i;
	/* every level comes back exactly, at the start and after many frames */
	for (v = 0; v < 256; v++) row[v] = grey(v);
	pa_ghost_row(row, 256, h, PA_GHOST_AGB, 1);
	for (f = 0; f < 40; f++) {
		for (v = 0; v < 256; v++) CHECK(row[v] == grey(v), "level %u shows %08x (frame %u)", v, row[v], f);
		pa_ghost_row(row, 256, h, PA_GHOST_AGB, 0);
	}
	/* a step: black to white and back, each share */
	{
		static const unsigned as[2] = { PA_GHOST_AGB, PA_GHOST_SP };
		int k;
		for (k = 0; k < 2; k++) {
			unsigned a = as[k], got, frames;
			double share = a / 256.0;
			row[0] = grey(0); pa_ghost_row(row, 1, h, a, 1);
			row[0] = grey(255); pa_ghost_row(row, 1, h, a, 0);
			got = row[0] & 0xFF;
			CHECK(abs((int)got - (int)level_model(share)) <= 1, "share %u: the first step up shows %u, the model %u",
			      a, got, level_model(share));
			for (frames = 1; frames < 80 && (row[0] & 0xFF) != 255; frames++) { row[0] = grey(255); pa_ghost_row(row, 1, h, a, 0); }
			CHECK((row[0] & 0xFF) == 255, "share %u: never arrives on white", a);
			for (i = 0; i < 20; i++) { row[0] = grey(255); pa_ghost_row(row, 1, h, a, 0); CHECK(row[0] == grey(255), "share %u: leaves white", a); }
			printf("   share %u: the first step up shows %u (the model %u), on white after %u frames\n", a, got, level_model(share), frames);
			row[0] = grey(0); pa_ghost_row(row, 1, h, a, 0);
			got = row[0] & 0xFF;
			CHECK(abs((int)got - (int)level_model(1 - share)) <= 1, "share %u: the first step down shows %u, the model %u",
			      a, got, level_model(1 - share));
			for (frames = 1; frames < 80 && (row[0] & 0xFF) != 0; frames++) { row[0] = grey(0); pa_ghost_row(row, 1, h, a, 0); }
			CHECK(row[0] == grey(0), "share %u: never arrives on black", a);
			printf("   share %u: the first step down shows %u (the model %u), on black after %u frames\n", a, got, level_model(1 - share), frames);
		}
	}
	/* the channels on their own, and a = 256 shows each frame as it is */
	srand(7);
	for (i = 0; i < 64; i++) row[i] = 0xFF000000u | (unsigned)(rand() & 0xFFFFFF);
	pa_ghost_row(row, 64, h, 256u, 1);
	for (f = 0; f < 10; f++) {
		static unsigned int want[64];
		for (i = 0; i < 64; i++) want[i] = row[i] = 0xFF000000u | (unsigned)(rand() & 0xFFFFFF);
		pa_ghost_row(row, 64, h, 256u, 0);
		for (i = 0; i < 64; i++) CHECK(row[i] == want[i], "a = 256 changed a pixel");
	}
	row[0] = 0xFF00FF80u; pa_ghost_row(row, 1, h, PA_GHOST_AGB, 1);
	row[0] = 0xFFFF00FFu; pa_ghost_row(row, 1, h, PA_GHOST_AGB, 0);
	CHECK(((row[0] >> 16) & 0xFF) == level_model(0.5) || ((row[0] >> 16) & 0xFF) + 1 == level_model(0.5) ||
	      ((row[0] >> 16) & 0xFF) == level_model(0.5) + 1, "red's step %08x", row[0]);
	CHECK(((row[0] >> 8) & 0xFF) == level_model(0.5) || ((row[0] >> 8) & 0xFF) + 1 == level_model(0.5) ||
	      ((row[0] >> 8) & 0xFF) == level_model(0.5) + 1, "green's step %08x", row[0]);
	/* every last and new level, each share: the level shown is the model's within one, lies
	 * between the two, and is at least one level on */
	{
		static const unsigned as[2] = { PA_GHOST_AGB, PA_GHOST_SP };
		unsigned p, n, k, got, want, d, worst = 0, off = 0;
		for (k = 0; k < 2; k++)
			for (p = 0; p < 256; p++)
				for (n = 0; n < 256; n++) {
					double lp = pow(p / 255.0, 2.2), ln = pow(n / 255.0, 2.2);
					want = level_model(lp + (ln - lp) * as[k] / 256.0);
					row[0] = grey(p); pa_ghost_row(row, 1, h, as[k], 1);
					row[0] = grey(n); pa_ghost_row(row, 1, h, as[k], 0);
					got = row[0] & 0xFF;
					d = got > want ? got - want : want - got;
					if (d > worst) worst = d;
					if (d) off++;
					CHECK(d <= 1, "share %u: %u to %u shows %u, the model %u", as[k], p, n, got, want);
					CHECK(n >= p ? got >= p && got <= n : got <= p && got >= n, "share %u: %u to %u shows %u, not between",
					      as[k], p, n, got);
					CHECK(p == n ? got == p : got != p, "share %u: %u to %u stays on %u", as[k], p, n, got);
				}
		printf("   every level pair, both shares: %u of 131072 one level off the model (forced steps and rounding), %u at most\n",
		       off, worst);
	}
	CHECK(pa_ghost_hist(160 * 240) != 0, "no memory for the GBA's frame");
	CHECK(pa_ghost_hist(1024 * 1024) == 0, "memory past the window");
}

int main(void)
{
	test_grid();
	test_ghost();
	if (bad) { printf("   %d checks failed\n", bad); return 1; }
	return 0;
}
