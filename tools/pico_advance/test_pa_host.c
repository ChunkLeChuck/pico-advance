/* Host test of emu/gba/pa_cc.c (test_pa.sh): built natively with zlib standing in for the LK's zunzip.
 *  1. pa_cc_lut() for each profile equals the planes of pa_cc_lut.c inflated here, in ARGB8888 with
 *     alpha 255, also after switching profiles back and forth, and pure red, green and blue each
 *     strongest in their own byte; None is each 5 bit level widened (c << 3 | c >> 2); the gone
 *     Micro (2) is the GBA's, the gone DS Lite (3) and a value out of range the SP's;
 *  2. pa_cc_index() gets back every GBA colour from the core's RGB565 (armGBA toRgb565, copied);
 *  3. pa_screen_step() goes SP, GBA, None and back, from any saved value.
 * PA_BREAK=1 uses a wrong index (green's low bit kept) as the negative control: test 2 must fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "../../emu/gba/pa_cc.h"

extern const unsigned char pa_cc_sp101_z[], pa_cc_agb001_z[];
extern const unsigned int pa_cc_sp101_zlen, pa_cc_agb001_zlen;

static int s_profile;
int ayaneo_get_color_correct(void) { return s_profile; }

/* the LK's memory window (ayaneo_rewind.c), here a static buffer filled with junk: the table and
 * the planes must not depend on what the window held before */
static unsigned int s_window[0x200000 / 4];
void *ayaneo_pacc_arena(unsigned int *size)
{
	static int filled;
	if (!filled) { memset(s_window, 0xA5, sizeof(s_window)); filled = 1; }
	*size = sizeof(s_window);
	return s_window;
}

int zunzip(unsigned char *src, unsigned long *lenp, void *dst, int dstlen, int offset)
{
	z_stream s;
	memset(&s, 0, sizeof(s));
	if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return -1;
	s.next_in = src + offset;
	s.avail_in = (unsigned)(*lenp - offset);
	s.next_out = dst;
	s.avail_out = (unsigned)dstlen;
	if (inflate(&s, Z_FINISH) != Z_STREAM_END) { inflateEnd(&s); return -1; }
	*lenp = s.total_out;
	inflateEnd(&s);
	return 0;
}

/* armGBA upstream src/video/render.c */
static unsigned short toRgb565(unsigned color)
{
	unsigned g = (color >> 5) & 0x1F;
	return (unsigned short)(((color & 0x1F) << 11) | (g << 6) | ((g >> 4) << 5) | ((color >> 10) & 0x1F));
}

/* p: the setting's value; want: the profile its table must be (0 SP, 1 GBA, 4 None) */
static int check_profile(int p, int want_p)
{
	static const unsigned char *const z[2] = { pa_cc_sp101_z, pa_cc_agb001_z };
	const unsigned int *const zl[2] = { &pa_cc_sp101_zlen, &pa_cc_agb001_zlen };
	static unsigned char planes[3 * 32768];
	unsigned long len;
	const unsigned int *lut;
	unsigned i, bad = 0;
	s_profile = p;
	lut = pa_cc_lut();
	if (!lut) { printf("profile %d: no table\n", p); return 1; }
	if (want_p == 4) {	/* None: each 5 bit level as the core widens it (8 c + c / 4) */
		for (i = 0; i < 32768u; i++) {
			unsigned r = i >> 10, g = (i >> 5) & 31u, b = i & 31u;
			unsigned w = 0xFF000000u | (r * 8 + r / 4) << 16 | (g * 8 + g / 4) << 8 | (b * 8 + b / 4);
			if (lut[i] != w && bad++ < 4) printf("profile %d: [%u] %08x, want %08x\n", p, i, lut[i], w);
		}
		printf("profile %d (None): %u of 32768 entries wrong\n", p, bad);
		return bad != 0;
	}
	len = *zl[want_p];
	if (zunzip((unsigned char *)z[want_p], &len, planes, sizeof(planes), 0) || len != sizeof(planes)) {
		printf("profile %d: inflate failed\n", p);
		return 1;
	}
	for (i = 0; i < 32768u; i++) {
		unsigned want = 0xFF000000u | (planes[i] << 16) | (planes[32768 + i] << 8) | planes[65536 + i];
		if (lut[i] != want && bad++ < 4) printf("profile %d: [%u] %08x, want %08x\n", p, i, lut[i], want);
	}
	printf("profile %d: %u of 32768 entries wrong\n", p, bad);
	/* the channels in the LK's ARGB order (red at bit 16): the GBA's pure red, green and blue
	 * (index r << 10 | g << 5 | b) must each come out strongest in their own byte */
	{
		static const unsigned idx[3] = { 31u << 10, 31u << 5, 31u };
		unsigned c, ch;
		for (c = 0; c < 3; c++)
			for (ch = 0; ch < 3; ch++)
				if (ch != c && ((lut[idx[c]] >> (16 - 8 * ch)) & 0xff) >= ((lut[idx[c]] >> (16 - 8 * c)) & 0xff)) {
					printf("profile %d: pure colour %u is %08x, not strongest in its own channel\n", p, c, lut[idx[c]]);
					bad++;
				}
	}
	return bad != 0;
}

int main(void)
{
	int fail = 0, brk = getenv("PA_BREAK") != 0;
	unsigned r, g, b, bad = 0;
	fail |= check_profile(0, 0);
	fail |= check_profile(1, 1);
	fail |= check_profile(2, 1);   /* the gone Micro: the GBA's */
	fail |= check_profile(3, 0);   /* the gone DS Lite: the SP's */
	fail |= check_profile(4, 4);
	fail |= check_profile(0, 0);   /* back again: the table is rebuilt, not left on the last profile */
	fail |= check_profile(4, 4);
	fail |= check_profile(1, 1);
	fail |= check_profile(5, 0);   /* out of range: the SP's */
	fail |= check_profile(-1, 0);
	{	/* the Screen row: SP > GBA > None > SP, and back; a saved 2 or 3 steps from its new value */
		static const int v[7] = { 0, 1, 4, 2, 3, 5, -1 }, up[7] = { 1, 4, 0, 4, 1, 1, 1 }, down[7] = { 4, 0, 1, 0, 4, 4, 4 };
		int k, n = 0;
		for (k = 0; k < 7; k++)
			if (pa_screen_step(v[k], 1) != up[k] || pa_screen_step(v[k], -1) != down[k]) {
				printf("step from %d: %d / %d, want %d / %d\n", v[k], pa_screen_step(v[k], 1), pa_screen_step(v[k], -1), up[k], down[k]);
				n++;
			}
		printf("screen step: %d of 7 wrong\n", n);
		fail |= n != 0;
	}
	for (r = 0; r < 32; r++)
		for (g = 0; g < 32; g++)
			for (b = 0; b < 32; b++) {
				unsigned v = toRgb565(r | g << 5 | b << 10);   /* the GBA's BGR555 */
				unsigned idx = brk ? (((v >> 11) << 10) | (((v >> 5) & 0x1F) << 5) | (v & 0x1F)) : pa_cc_index(v);
				if (idx != (r << 10 | g << 5 | b)) bad++;
			}
	printf("index: %u of 32768 GBA colours not recovered\n", bad);
	fail |= bad != 0;
	printf(fail ? "FAIL\n" : "ok\n");
	return fail;
}
