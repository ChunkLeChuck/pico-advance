/*
 * pico_rec.c - a screen recorder for the project page's clips (make PICO_REC=yes; never in a
 * release). Every picture the screen shows goes into the largest rewind island, which
 * ayaneo_rewind.c leaves to it in this build, with the buttons held at the time; a PC fetches it
 * over USB (oem rec, bench/kpa_rec.py) and draws the clip:
 *   game     the GBA frame as its colours after the colour profile and the ghosting (pa_prescale's
 *            rows, 32 bit), with the scale and the LCD factors it was drawn with, so the PC draws
 *            the 960x640 picture exactly as the console does
 *   canvas   the shelf, a menu or a transition: the 960x640 picture as shown, only when it differs
 *            from the last one
 *   overlay  the in-game layer over the game (the menu, an achievement card): its picture when it
 *            is painted, the columns shown, and when it goes
 * It starts with oem rec:start, or at the next boot after oem rec:boot (a flag file on the card),
 * and stops with oem rec:stop or when the island is full.
 *
 * The island: a 4 KB head (struct rec_head), then the records, each a 512 byte struct rec_hdr and
 * its data, at 64 byte steps.
 */
#include <string.h>
#include <stdint.h>
#include <printf.h>
#include <kernel/thread.h>
#include "fat_wr.h"
#include "pico_rec.h"

extern unsigned gpt4_get_current_tick(void);
volatile unsigned int g_pico_input_last;	/* pico_input_raw: the buttons last read */

#define REC_HEAD_MAGIC	0x48435250u	/* "PRCH" */
#define REC_MAGIC	0x43455252u	/* "RREC" */
#define REC_HEAD_BYTES	4096u
#define REC_HDR_BYTES	512u
enum { REC_GAME = 1, REC_CANVAS, REC_OVERLAY, REC_OVERLAY_OFF };
#define REC_PREMUL	1u

struct rec_head {
	uint32_t magic, version, used, records, full, t0;
};
struct rec_hdr {
	uint32_t magic;
	uint16_t kind, flags;
	uint32_t tick;			/* gpt4 ticks, 13 MHz */
	uint32_t keys;			/* the buttons (pico_input.h PB_ bits) */
	uint32_t len;			/* data bytes after the 512 */
	uint16_t w, h;			/* the data's picture */
	uint16_t a, b;			/* game: the scale across and down; overlay: the columns shown */
	uint16_t turned, rsv;
	uint16_t mask[8][8][3];		/* game: the LCD factors in 1/256 */
	uint16_t rect[4];		/* game: where the picture goes on the screen (x, y, w, h) */
};

volatile int g_rec_on;
volatile int g_rec_fake_power;		/* oem rec:power: the power key reads held, the power off parks */
static uint8_t *s_base;
static unsigned s_size;
static struct rec_hdr *s_game;		/* the game record pa_prescale is filling */
static const uint8_t *s_last_canvas;	/* the last canvas record's data, to leave out repeats */
static unsigned s_last_canvas_len;

static struct rec_head *head(void) { return (struct rec_head *)s_base; }

/* room for a record of len data bytes, its header filled but for the kind's own fields; NULL
 * when not recording, or the island is full (which stops it) */
static struct rec_hdr *rec_take(unsigned kind, unsigned len)
{
	struct rec_hdr *r = 0;
	unsigned need = (REC_HDR_BYTES + len + 63u) & ~63u;
	enter_critical_section();
	if (g_rec_on && s_base) {
		struct rec_head *hd = head();
		if (need > s_size - hd->used) {
			hd->full = 1;
			g_rec_on = 0;
		} else {
			r = (struct rec_hdr *)(s_base + hd->used);
			hd->used += need;
			hd->records++;
		}
	}
	exit_critical_section();
	if (r) {
		if (kind != REC_CANVAS)		/* the next canvas is new after anything else */
			s_last_canvas = 0;
		memset(r, 0, REC_HDR_BYTES);
		r->magic = REC_MAGIC;
		r->kind = (uint16_t)kind;
		r->tick = gpt4_get_current_tick();
		r->keys = g_pico_input_last;
		r->len = len;
	}
	return r;
}

unsigned int *pico_rec_game_rows(unsigned sw, unsigned sh)
{
	struct rec_hdr *r;
	if (!g_rec_on || !(r = rec_take(REC_GAME, sw * sh * 4u)))
		return 0;
	r->w = (uint16_t)sw;
	r->h = (uint16_t)sh;
	s_game = r;
	return (unsigned int *)((uint8_t *)r + REC_HDR_BYTES);
}

void pico_rec_game_done(unsigned ph, unsigned pv, int turned, const unsigned short (*mask)[8][3],
			const int rect[4])
{
	struct rec_hdr *r = s_game;
	int i;
	if (!r) return;
	r->a = (uint16_t)ph;
	r->b = (uint16_t)pv;
	r->turned = (uint16_t)turned;
	memcpy(r->mask, mask, sizeof r->mask);
	for (i = 0; i < 4; i++)
		r->rect[i] = (uint16_t)rect[i];
	s_game = 0;
}

void pico_rec_canvas(const unsigned int *src, unsigned w, unsigned h, unsigned pitch)
{
	unsigned y, row = w * 4u, len = row * h;
	struct rec_hdr *r;
	uint8_t *d;
	if (!g_rec_on) return;
	if (s_last_canvas && s_last_canvas_len == len) {	/* the same picture again: nothing new */
		for (y = 0; y < h; y++)
			if (memcmp(s_last_canvas + y * row, src + y * pitch, row)) break;
		if (y == h) return;
	}
	if (!(r = rec_take(REC_CANVAS, len))) return;
	r->w = (uint16_t)w;
	r->h = (uint16_t)h;
	d = (uint8_t *)r + REC_HDR_BYTES;
	for (y = 0; y < h; y++)
		memcpy(d + y * row, src + y * pitch, row);
	s_last_canvas = d;
	s_last_canvas_len = len;
}

void pico_rec_overlay(const unsigned int *src, unsigned w, unsigned h, unsigned pitch, unsigned x0,
		      unsigned x1, int premul)
{
	unsigned y, row = w * 4u;
	struct rec_hdr *r;
	uint8_t *d;
	if (!g_rec_on || !(r = rec_take(REC_OVERLAY, row * h))) return;
	r->w = (uint16_t)w;
	r->h = (uint16_t)h;
	r->a = (uint16_t)x0;
	r->b = (uint16_t)x1;
	r->flags = premul ? REC_PREMUL : 0;
	d = (uint8_t *)r + REC_HDR_BYTES;
	for (y = 0; y < h; y++)
		memcpy(d + y * row, src + y * pitch, row);
}

void pico_rec_overlay_off(void)
{
	if (g_rec_on) rec_take(REC_OVERLAY_OFF, 0);
}

void pico_rec_region(void *base, unsigned size)
{
	s_base = (uint8_t *)base;
	s_size = size;
}

void pico_rec_start(void)
{
	struct rec_head *hd;
	if (!s_base) return;
	g_rec_on = 0;
	hd = head();
	memset(hd, 0, REC_HEAD_BYTES);
	hd->magic = REC_HEAD_MAGIC;
	hd->version = 2;
	hd->used = REC_HEAD_BYTES;
	hd->t0 = gpt4_get_current_tick();
	s_game = 0;
	s_last_canvas = 0;
	g_rec_on = 1;
}

void pico_rec_stop(void) { g_rec_on = 0; }

/* the boot flag: a file on the card's root whose first byte is '1' starts a recording at boot
 * (rewritten as '0' first, so the boot after is a normal one) */
#define REC_FLAG_DIR	"/"
#define REC_FLAG_NAME	"RECBOOT.FLG"
int pico_rec_arm_boot(fat_vol *v)
{
	return v ? fat_wr_put(v, REC_FLAG_DIR, REC_FLAG_NAME, "1", 1) : -1;
}

void pico_rec_boot(fat_vol *v)
{
	fat_file f;
	char c = 0;
	if (!v || !s_base || fat_open(v, REC_FLAG_DIR REC_FLAG_NAME, &f) != 0) return;
	if (fat_read(&f, 0, &c, 1) == 1 && c == '1') {
		fat_wr_put(v, REC_FLAG_DIR, REC_FLAG_NAME, "0", 1);
		pico_rec_start();
	}
}

void pico_rec_report(void (*line)(const char *))
{
	char s[64];
	struct rec_head *hd = head();
	if (!s_base) { line("rec: no memory (rewind not mapped)"); return; }
	snprintf(s, sizeof s, "rec %s base=%08x size=%u MB", g_rec_on ? "on" : "off",
		 (unsigned)(uintptr_t)s_base, s_size >> 20);
	line(s);
	if (hd->magic == REC_HEAD_MAGIC) {
		snprintf(s, sizeof s, "used=%u records=%u full=%u", hd->used, hd->records, hd->full);
		line(s);
	}
}

/* len bytes of the island from off, NULL when outside it */
const void *pico_rec_bytes(unsigned off, unsigned len)
{
	if (!s_base || off > s_size || len > s_size - off) return 0;
	return s_base + off;
}
