/*
 * pico_sbc.c - the SBC encoder (pico_sbc.h), written from the A2DP specification's SBC appendix:
 * the 80 tap analysis filter bank, scale factors, joint stereo by subband, loudness bit
 * allocation, the frame CRC. 8 subbands, 16 blocks, joint stereo only.
 */
#include <string.h>
#include "pico_sbc.h"

#define SB	8
#define BLK	16
#define FB	12		/* fraction bits of the subband samples (PCM units) */

/* the spec's prototype filter p[0..40], p[n] = p[80-n], in Q31 (the compiler converts) */
#define Q31(f)	((int32_t)((f) * 2147483648.0 + ((f) >= 0 ? 0.5 : -0.5)))
static const int32_t s_proto[41] = {
	Q31(0.00000000E+00), Q31(1.56575398E-04), Q31(3.43256425E-04), Q31(5.54620202E-04),
	Q31(8.23919506E-04), Q31(1.13992507E-03), Q31(1.47640169E-03), Q31(1.78371725E-03),
	Q31(2.01182542E-03), Q31(2.10371989E-03), Q31(1.99454554E-03), Q31(1.61656283E-03),
	Q31(9.02154502E-04), Q31(-1.78805361E-04), Q31(-1.64973098E-03), Q31(-3.49717454E-03),
	Q31(-5.65949473E-03), Q31(-8.02941163E-03), Q31(-1.04584443E-02), Q31(-1.27472335E-02),
	Q31(-1.46525263E-02), Q31(-1.59045603E-02), Q31(-1.62208471E-02), Q31(-1.53184106E-02),
	Q31(-1.29371806E-02), Q31(-8.85757540E-03), Q31(-2.92408442E-03), Q31(4.91578024E-03),
	Q31(1.46404076E-02), Q31(2.61098752E-02), Q31(3.90751381E-02), Q31(5.31873032E-02),
	Q31(6.79989431E-02), Q31(8.29847578E-02), Q31(9.75753918E-02), Q31(1.11196689E-01),
	Q31(1.23264548E-01), Q31(1.33264415E-01), Q31(1.40753505E-01), Q31(1.45389847E-01),
	Q31(1.46955068E-01),
};

/* the analysis matrix cos((i + 0.5)(k - 4) pi / 8), Q24 */
static const int32_t s_m[SB][16] = {
	{ 11863283, 13949745, 15500126, 16454846, 16777216, 16454846, 15500126, 13949745, 11863283, 9320922, 6420363, 3273072, 0, -3273072, -6420363, -9320922 },
	{ -11863283, -3273072, 6420363, 13949745, 16777216, 13949745, 6420363, -3273072, -11863283, -16454846, -15500126, -9320922, 0, 9320922, 15500126, 16454846 },
	{ -11863283, -16454846, -6420363, 9320922, 16777216, 9320922, -6420363, -16454846, -11863283, 3273072, 15500126, 13949745, 0, -13949745, -15500126, -3273072 },
	{ 11863283, -9320922, -15500126, 3273072, 16777216, 3273072, -15500126, -9320922, 11863283, 13949745, -6420363, -16454846, 0, 16454846, 6420363, -13949745 },
	{ 11863283, 9320922, -15500126, -3273072, 16777216, -3273072, -15500126, 9320922, 11863283, -13949745, -6420363, 16454846, 0, -16454846, 6420363, 13949745 },
	{ -11863283, 16454846, -6420363, -9320922, 16777216, -9320922, -6420363, 16454846, -11863283, -3273072, 15500126, -13949745, 0, 13949745, -15500126, 3273072 },
	{ -11863283, 3273072, 6420363, -13949745, 16777216, -13949745, 6420363, 3273072, -11863283, 16454846, -15500126, 9320922, 0, -9320922, 15500126, -16454846 },
	{ 11863283, -13949745, 15500126, -16454846, 16777216, -16454846, 15500126, -13949745, 11863283, -9320922, 6420363, -3273072, 0, 3273072, -6420363, 9320922 },
};

/* the loudness allocation's offsets, by sample rate */
static const signed char s_offset8[4][SB] = {
	{ -2, 0, 0, 0, 0, 0, 0, 1 }, { -3, 0, 0, 0, 0, 0, 1, 2 },
	{ -4, 0, 0, 0, 0, 0, 1, 2 }, { -4, 0, 0, 0, 0, 0, 1, 2 },
};

void pico_sbc_init(struct pico_sbc *e, unsigned freq, unsigned bitpool)
{
	memset(e->x, 0, sizeof e->x);
	e->freq = freq & 3u;
	e->bitpool = bitpool < 2 ? 2 : bitpool > 64 ? 64 : bitpool;
}

unsigned pico_sbc_frame_len(const struct pico_sbc *e)
{
	return 4 + SB + (SB + BLK * e->bitpool + 7) / 8;	/* header, scale factors, join + samples */
}

/* one block of 8 samples of one channel (every second s16 of pcm) into its 8 subband samples */
static void analyse(int32_t *x, const int16_t *pcm, int32_t *s)
{
	int64_t y[16];
	int i, j;
	memmove(x + 8, x, 72 * sizeof *x);
	for (i = 0; i < 8; i++)
		x[7 - i] = pcm[i * 2];			/* the oldest to X[7], the newest to X[0] */
	for (i = 0; i < 16; i++) {
		int64_t acc = 0;
		for (j = 0; j < 5; j++) {
			int n = i + 16 * j;
			int32_t c = s_proto[n <= 40 ? n : 80 - n];
			acc += (int64_t)(j & 1 ? -c : c) * x[n];	/* C[n] = p[n] (-1)^(n / 16) */
		}
		y[i] = acc >> 16;			/* Q15 */
	}
	for (i = 0; i < SB; i++) {
		int64_t acc = 0;
		for (j = 0; j < 16; j++)
			acc += (int64_t)s_m[i][j] * y[j];	/* Q39 */
		s[i] = (int32_t)((acc + (1ll << (38 - FB))) >> (39 - FB));
	}
}

static unsigned scale_factor(uint32_t maxabs)
{
	unsigned s = 0;
	while (s < 15 && maxabs > (1u << (s + 1 + FB)))
		s++;
	return s;
}

/* the spec's loudness allocation for stereo and joint stereo (both channels share the bitpool) */
static void allocate(unsigned freq, unsigned bitpool, const unsigned sf[2][SB], int bits[2][SB])
{
	int need[2][SB], max = 0, count = 0, slice, slices = 0, ch, sb, pool = (int)bitpool;
	for (ch = 0; ch < 2; ch++)
		for (sb = 0; sb < SB; sb++) {
			int l = (int)sf[ch][sb] - s_offset8[freq][sb];
			need[ch][sb] = !sf[ch][sb] ? -5 : l > 0 ? l / 2 : l;
			if (need[ch][sb] > max)
				max = need[ch][sb];
		}
	slice = max + 1;
	do {
		slice--;
		count += slices;
		slices = 0;
		for (ch = 0; ch < 2; ch++)
			for (sb = 0; sb < SB; sb++) {
				if (need[ch][sb] > slice + 1 && need[ch][sb] < slice + 16)
					slices++;
				else if (need[ch][sb] == slice + 1)
					slices += 2;
			}
	} while (count + slices < pool && slice > -40);	/* (-40: never reached at bitpool <= 64) */
	if (count + slices == pool) {
		count += slices;
		slice--;
	}
	for (ch = 0; ch < 2; ch++)
		for (sb = 0; sb < SB; sb++) {
			int b = need[ch][sb] - slice;
			bits[ch][sb] = need[ch][sb] < slice + 2 ? 0 : b > 16 ? 16 : b;
		}
	ch = sb = 0;
	while (count < pool && sb < SB) {
		if (bits[ch][sb] >= 2 && bits[ch][sb] < 16) {
			bits[ch][sb]++;
			count++;
		} else if (need[ch][sb] == slice + 1 && pool > count + 1) {
			bits[ch][sb] = 2;
			count += 2;
		}
		if (ch == 1) { ch = 0; sb++; } else ch = 1;
	}
	ch = sb = 0;
	while (count < pool && sb < SB) {
		if (bits[ch][sb] < 16) {
			bits[ch][sb]++;
			count++;
		}
		if (ch == 1) { ch = 0; sb++; } else ch = 1;
	}
}

/* CRC-8, x^8 + x^4 + x^3 + x^2 + 1, from 0x0F, most significant bit first */
static uint8_t crc8(const uint8_t *p, unsigned n, uint8_t crc)
{
	unsigned i, b;
	for (i = 0; i < n; i++)
		for (b = 0; b < 8; b++) {
			unsigned fb = ((crc >> 7) ^ (p[i] >> (7 - b))) & 1u;
			crc = (uint8_t)(crc << 1);
			if (fb)
				crc ^= 0x1d;
		}
	return crc;
}

unsigned pico_sbc_encode(struct pico_sbc *e, const int16_t *pcm, uint8_t *out)
{
	int32_t s[BLK][2][SB];
	unsigned sf[2][SB], join = 0, blk, ch, sb, n;
	int bits[2][SB];
	uint32_t acc = 0;
	int have = 0;
	uint8_t c;

	for (blk = 0; blk < BLK; blk++)
		for (ch = 0; ch < 2; ch++)
			analyse(e->x[ch], pcm + blk * 16 + ch, s[blk][ch]);
	for (sb = 0; sb < SB; sb++) {
		uint32_t m[4] = { 0, 0, 0, 0 };
		for (blk = 0; blk < BLK; blk++) {
			int32_t l = s[blk][0][sb], r = s[blk][1][sb];
			int32_t v[4] = { l, r, (l + r) >> 1, (l - r) >> 1 };
			for (n = 0; n < 4; n++) {
				uint32_t a = (uint32_t)(v[n] < 0 ? -v[n] : v[n]);
				if (a > m[n]) m[n] = a;
			}
		}
		sf[0][sb] = scale_factor(m[0]);
		sf[1][sb] = scale_factor(m[1]);
		if (sb < SB - 1) {			/* the last subband is never joined */
			unsigned sm = scale_factor(m[2]), ss = scale_factor(m[3]);
			if (sm + ss < sf[0][sb] + sf[1][sb]) {
				join |= 0x80u >> sb;
				sf[0][sb] = sm;
				sf[1][sb] = ss;
				for (blk = 0; blk < BLK; blk++) {
					int32_t l = s[blk][0][sb], r = s[blk][1][sb];
					s[blk][0][sb] = (l + r) >> 1;
					s[blk][1][sb] = (l - r) >> 1;
				}
			}
		}
	}
	allocate(e->freq, e->bitpool, (const unsigned (*)[SB])sf, bits);

	out[0] = 0x9c;
	out[1] = (uint8_t)(e->freq << 6 | 3u << 4 | 3u << 2 | 0u << 1 | 1u);	/* 16 blocks, joint, loudness, 8 subbands */
	out[2] = (uint8_t)e->bitpool;
	out[4] = (uint8_t)join;
	for (ch = 0; ch < 2; ch++)
		for (sb = 0; sb < SB; sb += 2)
			out[5 + ch * 4 + sb / 2] = (uint8_t)(sf[ch][sb] << 4 | sf[ch][sb + 1]);
	c = crc8(out + 1, 2, 0x0f);
	out[3] = crc8(out + 4, 9, c);		/* the join bits and the scale factors: 72 bits */
	n = 13;
	for (blk = 0; blk < BLK; blk++)
		for (ch = 0; ch < 2; ch++)
			for (sb = 0; sb < SB; sb++) {
				int b = bits[ch][sb];
				int64_t lv, q;
				if (!b)
					continue;
				lv = (1 << b) - 1;
				q = (((int64_t)s[blk][ch][sb] + (1ll << (sf[ch][sb] + 1 + FB))) * lv) >>
				    (sf[ch][sb] + 2 + FB);
				if (q < 0) q = 0;
				if (q > lv) q = lv;
				acc = acc << b | (uint32_t)q;
				have += b;
				while (have >= 8) {
					have -= 8;
					out[n++] = (uint8_t)(acc >> have);
				}
			}
	if (have)
		out[n++] = (uint8_t)(acc << (8 - have));
	while (n < pico_sbc_frame_len(e))	/* a quiet frame can use less than the bitpool */
		out[n++] = 0;
	return n;
}
