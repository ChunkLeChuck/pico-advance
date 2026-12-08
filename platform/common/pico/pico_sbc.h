/*
 * pico_sbc.h - an SBC encoder (the codec every Bluetooth headphone takes, A2DP's mandatory one)
 * for the headphones' audio (pico_bt_audio.inc). One set-up only: 8 subbands, 16 blocks, joint
 * stereo, loudness allocation; the sample rate and the bitpool are the headphones' choice. Integer
 * only (no FPU use in LK threads).
 */
#ifndef PICO_SBC_H
#define PICO_SBC_H

#include <stdint.h>

#define SBC_FRAME_SAMPLES	128		/* stereo frames in, per SBC frame */
enum { SBC_FREQ_16K, SBC_FREQ_32K, SBC_FREQ_44K1, SBC_FREQ_48K };

struct pico_sbc {
	int32_t x[2][80];			/* the last 80 input samples of each channel, newest first */
	unsigned freq, bitpool;
};

void pico_sbc_init(struct pico_sbc *e, unsigned freq, unsigned bitpool);
/* the bytes each frame takes */
unsigned pico_sbc_frame_len(const struct pico_sbc *e);
/* one frame from SBC_FRAME_SAMPLES stereo frames (s16, L R interleaved) into out; its length */
unsigned pico_sbc_encode(struct pico_sbc *e, const int16_t *pcm, uint8_t *out);

#endif
