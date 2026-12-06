/* pure-advance: the GBA screen's colour in 24 bits.
 *
 * Pokefan531's measured LCD profiles (emu/gba/pa_cc_lut.c, made by tools/pure_advance/gen_cc_lut.py):
 * the GBA SP AGS-101 (the default) and the GBA AGB-001. The persisted colour setting picks one
 * (ayaneo_get_color_correct: 0 = AGS-101, 1 = AGB-001; there is no uncorrected choice).
 *
 * The profile in use is inflated once into a 32768 entry ARGB8888 table, indexed by the GBA's own
 * 15 bit colour. The core hands the LK RGB565 with green widened as g6 = g5 << 1 | g5 >> 4
 * (armGBA video/render.c toRgb565), so g6 >> 1 is the GBA's exact green: no colour is lost on the
 * way. pa_cc_index turns a pixel of that frame into the table index.
 *
 * Both the table (128 KB) and the planes it is built from (96 KB) live in a memory window of their
 * own (ayaneo_pacc_arena, platform/common/pico/ayaneo_rewind.c), not the LK heap (466 KB in all). */
#include "pa_cc.h"

extern const unsigned char pa_cc_sp101_z[], pa_cc_agb001_z[];
extern const unsigned int pa_cc_sp101_zlen, pa_cc_agb001_zlen;
extern int zunzip(unsigned char *src, unsigned long *lenp, void *dst, int dstlen, int offset);
extern int ayaneo_get_color_correct(void);
extern void *ayaneo_pacc_arena(unsigned int *size);

#define PA_CC_N 32768u

static unsigned int *s_lut;
static unsigned char *s_pl;      /* the three inflated planes, right after the table */
static int s_lut_profile = -1;   /* the profile s_lut holds, -1 = none */
static int s_fail_profile = -1;  /* a profile that failed to build: not tried again every frame */
volatile int g_dbg_pa_cc_fail;   /* oem diag: the last failure to build the table (1 no memory window, 2 inflate) */

static const unsigned int *pa_cc_fail(int p, int why)
{
	s_fail_profile = p;
	g_dbg_pa_cc_fail = why;
	return s_lut_profile >= 0 ? s_lut : 0;   /* keep the profile there is, or none */
}

const unsigned int *pa_cc_lut(void)
{
	int p = ayaneo_get_color_correct() ? 1 : 0;
	const unsigned char *pl;
	unsigned long zlen;
	unsigned i;

	if (p == s_lut_profile)
		return s_lut;
	if (p == s_fail_profile)
		return s_lut_profile >= 0 ? s_lut : 0;
	if (!s_lut) {
		unsigned int have = 0;
		unsigned char *a = (unsigned char *)ayaneo_pacc_arena(&have);
		if (!a || have < 7u * PA_CC_N)
			return pa_cc_fail(p, 1);
		s_lut = (unsigned int *)a;
		s_pl = a + 4u * PA_CC_N;
	}
	zlen = p ? pa_cc_agb001_zlen : pa_cc_sp101_zlen;
	if (zunzip((unsigned char *)(p ? pa_cc_agb001_z : pa_cc_sp101_z), &zlen, s_pl, (int)(3u * PA_CC_N), 0) != 0 ||
	    zlen != 3u * PA_CC_N)
		return pa_cc_fail(p, 2);
	pl = s_pl;
	for (i = 0; i < PA_CC_N; i++)
		s_lut[i] = 0xFF000000u | ((unsigned int)pl[i] << 16) | ((unsigned int)pl[PA_CC_N + i] << 8) |
			   pl[2u * PA_CC_N + i];
	s_lut_profile = p;
	return s_lut;
}
