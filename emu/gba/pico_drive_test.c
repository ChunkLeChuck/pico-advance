/*
 * pico_drive_test.c - pico_drive.c's SCSI side on the PC.
 *
 *   pico_drive_test.sh
 *
 * The card is 4096 blocks in memory, the computer a byte stream each way. Checked: INQUIRY and the
 * capacity, a write over two chunks read back, the data asked for padded with zeros, data sent and
 * not taken dropped (the next command still read right), a read past the end, a read that fails on
 * the card, Eject, a wrong direction, a bad wrapper ignored, and a failed bus.
 */
#include "pico_drive.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCKS 4096u
static uint8_t s_card[BLOCKS * 512];
static uint8_t s_out[1 << 20], s_in[1 << 20];	/* computer to console, console to computer */
static unsigned s_out_n, s_out_at, s_in_n;
static int s_in_fail, s_rd_fail_lba = -1;
static int s_bad;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); s_bad++; } } while (0)

static int t_in(void *b, unsigned n)
{
	if (s_in_fail) return -1;
	memcpy(s_in + s_in_n, b, n); s_in_n += n;
	return 0;
}
static int t_out(void *b, unsigned n)
{
	unsigned c = s_out_n - s_out_at < n ? s_out_n - s_out_at : n;
	memcpy(b, s_out + s_out_at, c); s_out_at += c;
	if (getenv("PA_BREAK") && c) c--;	/* the negative control: a byte lost on the way in */
	return (int)c;
}
static unsigned t_rd(uint32_t lba, uint32_t n, void *b)
{
	if (s_rd_fail_lba >= 0 && (uint32_t)s_rd_fail_lba >= lba && (uint32_t)s_rd_fail_lba < lba + n) return (unsigned)-1;
	memcpy(b, s_card + lba * 512u, n * 512u);
	return n;
}
static unsigned t_wr(uint32_t lba, uint32_t n, const void *b)
{
	memcpy(s_card + lba * 512u, b, n * 512u);
	return n;
}

static struct pd s_d;
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* one command: its wrapper, the data the computer sends; the console's answer in s_in */
static int cmd(const uint8_t *cb, int cblen, uint32_t want, int in, const void *data, unsigned dlen)
{
	static uint32_t tag = 0x1000;
	uint8_t w[31] = { 'U', 'S', 'B', 'C' };
	tag++;
	memcpy(w + 4, &tag, 4); memcpy(w + 8, &want, 4);
	w[12] = in ? 0x80 : 0; w[14] = (uint8_t)cblen;
	memcpy(w + 15, cb, (size_t)cblen);
	s_out_n = s_out_at = 0; s_in_n = 0;
	if (dlen) { memcpy(s_out, data, dlen); s_out_n = dlen; }
	return pd_command(&s_d, w, 31);
}
/* the status wrapper at the end of the answer: status, residue; the tag checked */
static int csw(uint32_t *residue)
{
	const uint8_t *c = s_in + s_in_n - 13;
	if (s_in_n < 13 || memcmp(c, "USBS", 4)) return -1;
	if (residue) *residue = le32(c + 8);
	return c[12];
}
static void rw10(uint8_t op, uint32_t lba, uint16_t n, uint8_t *cb)
{
	memset(cb, 0, 10);
	cb[0] = op; cb[2] = lba >> 24; cb[3] = lba >> 16; cb[4] = lba >> 8; cb[5] = lba;
	cb[7] = n >> 8; cb[8] = n;
}
static void sense(uint8_t key, uint8_t asc)
{
	uint8_t cb[6] = { 0x03, 0, 0, 0, 18, 0 };
	CHECK(cmd(cb, 6, 18, 1, 0, 0) == 0);
	CHECK(s_in_n == 18 + 13 && s_in[2] == key && s_in[12] == asc && csw(0) == 0);
}

int main(void)
{
	uint8_t cb[16], *data = malloc(200 * 512);
	uint32_t res, i;
	s_d.io.in = t_in; s_d.io.out = t_out; s_d.io.rd = t_rd; s_d.io.wr = t_wr;
	s_d.blocks = BLOCKS;
	s_d.buf = malloc(PD_CHUNK);

	/* INQUIRY: 36 bytes, a removable disk named Pico Advance */
	memset(cb, 0, 16); cb[0] = 0x12; cb[4] = 36;
	CHECK(cmd(cb, 6, 36, 1, 0, 0) == 0);
	CHECK(s_in_n == 36 + 13 && s_in[1] == 0x80 && !memcmp(s_in + 8, "Pico    Advance SD card ", 24));
	CHECK(csw(&res) == 0 && res == 0);
	CHECK(le32(s_in + 36 + 4) == 0x1001);	/* the command's own tag back */
	/* asked for more: padded with zeros, the residue says how much was not data */
	cb[4] = 255;
	CHECK(cmd(cb, 6, 255, 1, 0, 0) == 0);
	CHECK(s_in_n == 255 + 13 && s_in[200] == 0 && csw(&res) == 0 && res == 255 - 36);
	/* a vital product data page: none, the command fails, its data zeros */
	cb[1] = 1;
	CHECK(cmd(cb, 6, 255, 1, 0, 0) == 0 && s_in_n == 255 + 13 && s_in[1] == 0 && csw(0) == 1);
	sense(0x05, 0x24);
	/* READ CAPACITY(10), READ FORMAT CAPACITIES */
	memset(cb, 0, 16); cb[0] = 0x25;
	CHECK(cmd(cb, 10, 8, 1, 0, 0) == 0 && s_in_n == 8 + 13);
	CHECK(s_in[0] == 0 && s_in[2] == 0x0F && s_in[3] == 0xFF && s_in[6] == 2 && csw(0) == 0);
	memset(cb, 0, 16); cb[0] = 0x23; cb[8] = 252;
	CHECK(cmd(cb, 10, 252, 1, 0, 0) == 0 && s_in_n == 252 + 13);
	CHECK(s_in[3] == 8 && s_in[6] == 0x10 && s_in[8] == 2 && s_in[10] == 2 && csw(&res) == 0 && res == 240);
	/* MODE SENSE(6): a 4 byte header, not write protected */
	memset(cb, 0, 16); cb[0] = 0x1A; cb[2] = 0x3F; cb[4] = 192;
	CHECK(cmd(cb, 6, 192, 1, 0, 0) == 0 && s_in_n == 192 + 13 && s_in[0] == 3 && s_in[2] == 0 && csw(0) == 0);

	/* WRITE(10) of 100 blocks (two chunks) at 4000, read back the same */
	for (i = 0; i < 100 * 512; i++) data[i] = (uint8_t)(i * 7 + 3);
	rw10(0x2A, 3990, 100, cb);
	CHECK(cmd(cb, 10, 100 * 512, 0, data, 100 * 512) == 0 && s_out_at == 100 * 512);
	CHECK(csw(&res) == 0 && res == 0 && s_in_n == 13);
	CHECK(!memcmp(s_card + 3990 * 512, data, 100 * 512));
	rw10(0x28, 3990, 100, cb);
	CHECK(cmd(cb, 10, 100 * 512, 1, 0, 0) == 0 && s_in_n == 100 * 512 + 13);
	CHECK(!memcmp(s_in, data, 100 * 512) && csw(&res) == 0 && res == 0);
	/* the last block, and one past it: out of range, zeros, nothing read */
	rw10(0x28, BLOCKS - 1, 1, cb);
	CHECK(cmd(cb, 10, 512, 1, 0, 0) == 0 && csw(0) == 0);
	rw10(0x28, BLOCKS - 1, 2, cb);
	CHECK(cmd(cb, 10, 1024, 1, 0, 0) == 0 && s_in_n == 1024 + 13 && csw(&res) == 1 && res == 1024);
	sense(0x05, 0x21);
	/* a write past the end: its data dropped, the card as it was, the next command read right */
	memcpy(data, s_card + (BLOCKS - 1) * 512, 512);
	rw10(0x2A, BLOCKS - 1, 2, cb);
	memset(data + 512, 0xEE, 1024);
	CHECK(cmd(cb, 10, 1024, 0, data + 512, 1024) == 0 && s_out_at == 1024 && csw(0) == 1);
	CHECK(!memcmp(s_card + (BLOCKS - 1) * 512, data, 512));
	/* the card fails a read in the second chunk: the first chunk's data, then zeros, failed */
	for (i = 0; i < 100 * 512; i++) s_card[i] = 0x5A;
	s_rd_fail_lba = 70;
	rw10(0x28, 0, 100, cb);
	CHECK(cmd(cb, 10, 100 * 512, 1, 0, 0) == 0 && s_in_n == 100 * 512 + 13);
	CHECK(s_in[0] == 0x5A && s_in[64 * 512 - 1] == 0x5A && s_in[64 * 512] == 0 && csw(0) == 1);
	s_rd_fail_lba = -1;
	sense(0x03, 0x11);
	/* a READ marked as data to the console: refused, its data dropped */
	rw10(0x28, 0, 1, cb);
	CHECK(cmd(cb, 10, 512, 0, data, 512) == 0 && s_out_at == 512 && csw(&res) == 1 && res == 512);
	sense(0x05, 0x24);
	/* a command it does not know, with data to the console: dropped, the residue all of it */
	memset(cb, 0, 16); cb[0] = 0xC7;
	CHECK(cmd(cb, 10, 1000, 0, data, 1000) == 0 && s_out_at == 1000 && csw(&res) == 1 && res == 1000);
	sense(0x05, 0x20);
	/* SYNCHRONIZE CACHE, PREVENT ALLOW MEDIUM REMOVAL: done, nothing to say */
	memset(cb, 0, 16); cb[0] = 0x35;
	CHECK(cmd(cb, 10, 0, 0, 0, 0) == 0 && s_in_n == 13 && csw(0) == 0);
	memset(cb, 0, 16); cb[0] = 0x1E; cb[4] = 1;
	CHECK(cmd(cb, 6, 0, 0, 0, 0) == 0 && csw(0) == 0);
	/* a bad wrapper: ignored, no answer */
	{
		uint8_t w[31] = { 'U', 'S', 'B', 'X' };
		s_in_n = 0;
		CHECK(pd_command(&s_d, w, 31) == 1 && s_in_n == 0);
		w[3] = 'C';
		CHECK(pd_command(&s_d, w, 30) == 1 && s_in_n == 0);
	}
	/* the bus fails: the command says so */
	memset(cb, 0, 16); cb[0] = 0x12; cb[4] = 36;
	s_in_fail = 1;
	CHECK(cmd(cb, 6, 36, 1, 0, 0) < 0);
	s_in_fail = 0;
	/* Eject: START STOP UNIT with LoEj; then not ready, no medium, reads refused */
	CHECK(!s_d.ejected);
	memset(cb, 0, 16); cb[0] = 0x1B; cb[4] = 1;	/* Start: not an eject */
	CHECK(cmd(cb, 6, 0, 0, 0, 0) == 0 && !s_d.ejected);
	cb[4] = 0x32;	/* LoEj with a power condition: not an eject */
	CHECK(cmd(cb, 6, 0, 0, 0, 0) == 0 && !s_d.ejected);
	cb[4] = 2;
	CHECK(cmd(cb, 6, 0, 0, 0, 0) == 0 && csw(0) == 0 && s_d.ejected);
	memset(cb, 0, 16);
	CHECK(cmd(cb, 6, 0, 0, 0, 0) == 0 && csw(0) == 1);
	sense(0x02, 0x3A);
	rw10(0x28, 0, 1, cb);
	CHECK(cmd(cb, 10, 512, 1, 0, 0) == 0 && csw(0) == 1);
	/* a plain Stop (macOS stops an idle disk) does not end it */
	s_d.ejected = 0;
	memset(cb, 0, 16); cb[0] = 0x1B;
	CHECK(cmd(cb, 6, 0, 0, 0, 0) == 0 && csw(0) == 0 && !s_d.ejected);

	if (s_bad) printf("pico_drive: %d failed\n", s_bad);
	else printf("pico_drive: all passed\n");
	free(data); free(s_d.buf);
	return s_bad != 0;
}
