/* NEON test of pa_prescale_row_neon (platform/common/pico/ayaneo_rot_neon.c), built for 32 bit ARM
 * and run under qemu (test_pa.sh): its output against a plain C model, for every ph 1..4 and
 * pv 1..8, rows with and without a tail (widths 160, 240, 13), random pixels and random factor
 * tables, and the all-256 table, which must give back every pixel exactly.
 * PA_BREAK=1 changes one factor in the C model only, as the negative control: it must fail. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../platform/common/pico/ayaneo_rot_neon.c"

#define PITCH 1024u
static uint32_t src[1024], got[8 * PITCH], want[8 * PITCH];
static uint16_t m[8][8][3];

static uint32_t rnd(void)
{
	static uint32_t s = 12345u;
	s ^= s << 13; s ^= s >> 17; s ^= s << 5;
	return s;
}

static void model(unsigned sw, unsigned ph, unsigned pv, int brk)
{
	unsigned j, x, k;
	for (j = 0; j < pv; j++)
		for (x = 0; x < sw; x++) {
			uint32_t v = src[x], r = (v >> 16) & 0xff, g = (v >> 8) & 0xff, b = v & 0xff;
			for (k = 0; k < ph; k++) {
				uint32_t mr = m[j][k][0] + (brk && j == pv - 1 && k == ph - 1 ? 1u : 0u);
				want[j * PITCH + x * ph + k] = 0xFF000000u | (((r * mr) >> 8) << 16) |
							       (((g * m[j][k][1]) >> 8) << 8) | ((b * m[j][k][2]) >> 8);
			}
		}
}

int main(void)
{
	static const unsigned widths[3] = { 160, 240, 13 };
	int brk = getenv("PA_BREAK") != 0;
	unsigned w, ph, pv, t, i, j, k, c, cases = 0, bad = 0;
	for (t = 0; t < 2; t++)
		for (w = 0; w < 3; w++)
			for (ph = 1; ph <= 4; ph++)
				for (pv = 1; pv <= 8; pv++) {
					unsigned sw = widths[w];
					for (i = 0; i < sw; i++) src[i] = 0xFF000000u | (rnd() & 0xFFFFFFu);
					for (j = 0; j < 8; j++) for (k = 0; k < 8; k++) for (c = 0; c < 3; c++)
						m[j][k][c] = t ? (uint16_t)(rnd() % 257u) : 256u;
					for (i = 0; i < 8 * PITCH; i++) got[i] = want[i] = 0x12345678u;
					pa_prescale_row_neon(src, sw, got, PITCH, ph, pv, (const uint16_t (*)[8][3])m);
					model(sw, ph, pv, brk);
					cases++;
					for (i = 0; i < 8 * PITCH; i++)
						if (got[i] != want[i]) { bad++; break; }
					if (!t && !brk)   /* x1 everywhere: the exact colour */
						for (j = 0; j < pv; j++) for (i = 0; i < sw * ph; i++)
							if (got[j * PITCH + i] != src[i / ph]) { bad++; j = pv; break; }
				}
	printf("neon: %u of %u cases wrong\n%s\n", bad, cases, bad ? "FAIL" : "ok");
	return bad != 0;
}
