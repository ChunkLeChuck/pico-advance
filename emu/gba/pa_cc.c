/* Pico Advance: the GBA screen's colour in 24 bits.
 *
 * Pokefan531's measured LCD profiles (emu/gba/pa_cc_lut.c, made by tools/pico_advance/gen_cc_lut.py):
 * the GBA SP AGS-101 (the default), the GBA AGB-001, the Game Boy Micro OXY-001 and the DS Lite. The
 * persisted Screen setting picks one (ayaneo_get_color_correct, PA_SCREEN_*), or None: the game's
 * own colour, as an identity table (no table at all would be the old 12 bit correction's fallback).
 *
 * The profile in use is inflated once into a 32768 entry ARGB8888 table, indexed by the GBA's own
 * 15 bit colour. The core hands the LK RGB565 with green widened as g6 = g5 << 1 | g5 >> 4
 * (armGBA video/render.c toRgb565), so g6 >> 1 is the GBA's exact green: no colour is lost on the
 * way. pa_cc_index turns a pixel of that frame into the table index.
 *
 * Both the table (128 KB) and the planes it is built from (96 KB) live in a memory window of their
 * own (ayaneo_pacc_arena, platform/common/pico/ayaneo_rewind.c), not the LK heap (466 KB in all). */
#include "pa_cc.h"

extern const unsigned char pa_cc_sp101_z[], pa_cc_agb001_z[], pa_cc_oxy001_z[], pa_cc_dslite_z[];
extern const unsigned int pa_cc_sp101_zlen, pa_cc_agb001_zlen, pa_cc_oxy001_zlen, pa_cc_dslite_zlen;
extern int zunzip(unsigned char *src, unsigned long *lenp, void *dst, int dstlen, int offset);
extern int ayaneo_get_color_correct(void);
extern void *ayaneo_pacc_arena(unsigned int *size);

#define PA_CC_N 32768u

static unsigned int *s_lut;
static unsigned char *s_pl;      /* the three inflated planes, right after the table */
static int s_lut_profile = -1;   /* the profile s_lut holds, -1 = none */
static int s_fail_profile = -1;  /* a profile that failed to build: not tried again every frame */

/* no memory window, or the inflate failed */
static const unsigned int *pa_cc_fail(int p)
{
	s_fail_profile = p;
	return s_lut_profile >= 0 ? s_lut : 0;   /* keep the profile there is, or none */
}

const unsigned int *pa_cc_lut(void)
{
	static const unsigned char *const z[] = { pa_cc_sp101_z, pa_cc_agb001_z, pa_cc_oxy001_z, pa_cc_dslite_z };
	const unsigned int *const zl[] = { &pa_cc_sp101_zlen, &pa_cc_agb001_zlen, &pa_cc_oxy001_zlen, &pa_cc_dslite_zlen };
	int p = ayaneo_get_color_correct();
	const unsigned char *pl;
	unsigned long zlen;
	unsigned i;

	if (p < 0 || p >= PA_SCREENS) p = PA_SCREEN_SP;

	if (p == s_lut_profile)
		return s_lut;
	if (p == s_fail_profile)
		return s_lut_profile >= 0 ? s_lut : 0;
	if (!s_lut) {
		unsigned int have = 0;
		unsigned char *a = (unsigned char *)ayaneo_pacc_arena(&have);
		if (!a || have < 7u * PA_CC_N)
			return pa_cc_fail(p);
		s_lut = (unsigned int *)a;
		s_pl = a + 4u * PA_CC_N;
	}
	if (p == PA_SCREEN_NONE) {	/* each 5 bit level widened as the core does: c << 3 | c >> 2 */
		for (i = 0; i < PA_CC_N; i++) {
			unsigned r = i >> 10, g = (i >> 5) & 31u, b = i & 31u;
			s_lut[i] = 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
		}
		s_lut_profile = p;
		return s_lut;
	}
	zlen = *zl[p];
	if (zunzip((unsigned char *)z[p], &zlen, s_pl, (int)(3u * PA_CC_N), 0) != 0 || zlen != 3u * PA_CC_N)
		return pa_cc_fail(p);
	pl = s_pl;
	for (i = 0; i < PA_CC_N; i++)
		s_lut[i] = 0xFF000000u | ((unsigned int)pl[i] << 16) | ((unsigned int)pl[PA_CC_N + i] << 8) |
			   pl[2u * PA_CC_N + i];
	s_lut_profile = p;
	return s_lut;
}
