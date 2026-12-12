/*
 * pico_labels.c - Pico Advance: a cart label for each new game, made on the console. After the USB
 * drive, however it ended, the shelf looks over the GBA games once: each game with no label gets
 * slot's label scan (art.slot-cfw.fyi), found by its CRC, by the CRC of a patched game or fan
 * translation slot lists, or by its game code (the original cart's label, through libretro's serial
 * list), as tools/pico_advance/make_labels.py finds it on a computer. No menu, no setting.
 *
 * The order of events:
 *  - the drive ends: /gammaos/labels/pending.dat says "1" (a power off before the end: the next
 *    power on carries on);
 *  - the shelf, a frame at a time: no saved network, or no game without a label: "0", nothing more.
 *    Each game: a game that found nothing in the last 30 days (miss.dat, by name and size, then by
 *    CRC and size) is passed over; its CRC (256 KB a frame), the lists (lists.dat, a week old at
 *    most, else downloaded again), its scan, the label written beside the game, the cart drawn with
 *    it at once;
 *  - Wi-Fi: turned on as the work starts when it was off (and off again at the end, by the network
 *    service's thread: nobody waits for it), left on when it was on. Not online in 45 s, no
 *    lists, three failed downloads in a row or a card that takes no write: the work ends ("0"),
 *    the next drive tries again;
 *  - a game or the USB drive started (the shelf left), or a Link screen: the work stops, Wi-Fi as
 *    it was (the game starts at once); back on the shelf it carries on. Auto sleep waits while it
 *    runs;
 *  - the shelf shows "Labels 12/100" while it runs.
 *
 * The scans are lossy WebP, decoded by simplewebp (emu/gba/simplewebp, BSD-3-Clause) behind a guard:
 * "VP8 ", or "VP8X" with its alpha; 256 KB, 1024 wide or high and 512 K pixels at most; its memory
 * a fixed arena.
 */
#include <string.h>
#include <stdlib.h>
#ifdef PICO_LABELS_TEST
#include <stdio.h>
#else
#include <printf.h>
#endif
#include "pico_labels.h"

#ifndef PICO_LABELS_TEST
static inline int pl_abs(int v) { return v < 0 ? -v : v; }
#define abs pl_abs		/* (the LK's C library has none) */
#endif
#define SIMPLEWEBP_IMPLEMENTATION
#define SIMPLEWEBP_DISABLE_STDIO
#include "simplewebp/simplewebp.h"

/* ==== the label ================================================================================ */

static const struct { char code[5]; unsigned char shell; } k_codes[] = {	/* cart_shells.py's CODES */
	{ "AXV", 1 }, { "AXP", 2 }, { "BPE", 3 }, { "BPR", 4 }, { "BPG", 5 },
	{ "U3I", 6 }, { "U32", 6 }, { "U33", 6 },
	{ "V49", 7 }, { "KYGE", 8 }, { "KYGP", 8 }, { "RZW", 9 }, { "RZWJ", 10 },
};
static int alnum(unsigned char c) { return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'); }

/* the code's four letters first, then its first three, then its first letter (M: GBA Video) */
int pl_shell(const unsigned char *c)
{
	unsigned int i, k;
	for (i = 0; i < 4; i++) if (!alnum(c[i])) return 0;
	for (k = 4; k >= 3; k--)
		for (i = 0; i < sizeof k_codes / sizeof k_codes[0]; i++)
			if (strlen(k_codes[i].code) == k && !memcmp(k_codes[i].code, c, k)) return k_codes[i].shell;
	return c[0] == 'M' ? 11 : 0;
}

#ifdef PICO_LABELS_TEST
/* the desk fuzz: the same arena sums, but each block its own malloc, so the sanitizer sees its end */
int pl_test_malloc;
static void *pl_test_blocks[1 << 18];	/* (VP8L alpha: 5 trees a group, up to 65536 groups) */
static int pl_test_nblocks;
void pl_test_free_all(void) { while (pl_test_nblocks) free(pl_test_blocks[--pl_test_nblocks]); }
#endif

/* simplewebp's memory: one arena, taken in order, given back all at once */
struct bump { unsigned char *base; size_t at, cap; };
static void *bump_alloc(void *u, size_t n)
{
	struct bump *b = (struct bump *)u;
	size_t a = (b->at + 15u) & ~(size_t)15u;
	if (a > b->cap || n > b->cap - a) return 0;
	b->at = a + n;
#ifdef PICO_LABELS_TEST
	if (pl_test_malloc) {
		void *m;
		if (pl_test_nblocks == (int)(sizeof pl_test_blocks / sizeof *pl_test_blocks) || !(m = malloc(n ? n : 1))) {
			fprintf(stderr, "pl_test_malloc: out of blocks\n");
			abort();
		}
		return pl_test_blocks[pl_test_nblocks++] = m;
	}
#endif
	return b->base + a;
}
static void bump_free(void *u, void *m) { (void)u; (void)m; }
static uint32_t rd32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

unsigned int pl_webp_peak;	/* the most memory a decode took (the desk test sizes the arena by it) */
int pl_webp(const unsigned char *b, unsigned int n, unsigned char *arena, unsigned int cap,
	    unsigned char **rgb, int *w, int *h)
{
	struct bump bp;
	simplewebp_allocator al;
	simplewebp *wp = 0;
	size_t sw = 0, sh = 0, i;
	unsigned char *px;
	int ok = -1;
	/* the guard: RIFF and WEBP, then "VP8 " (a picture) or "VP8X" (a picture and its alpha, ALPH:
	 * some of slot's scans have round corners), the first chunk inside the answer */
	if (n < 30 || n > PL_WEBP_MAX || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WEBP", 4) ||
	    (memcmp(b + 12, "VP8 ", 4) && memcmp(b + 12, "VP8X", 4)) || rd32(b + 4) > n - 8 || rd32(b + 16) > n - 20)
		return -1;
	bp.base = arena; bp.at = 0; bp.cap = cap;
	al.alloc = bump_alloc; al.free = bump_free; al.userdata = &bp;
	if (simplewebp_load_from_memory((void *)b, n, &al, &wp) != SIMPLEWEBP_NO_ERROR) return -1;
	simplewebp_get_dimensions(wp, &sw, &sh);	/* (the VP8 frame's own size, the one decoded) */
	if (!simplewebp_is_lossless(wp) && sw >= 16 && sh >= 16 && sw <= PL_WEBP_SIDE && sh <= PL_WEBP_SIDE &&
	    sw * sh <= PL_WEBP_PIXELS && (px = (unsigned char *)bump_alloc(&bp, sw * sh * 4)) != 0 &&
	    simplewebp_decode(wp, px, 0) == SIMPLEWEBP_NO_ERROR) {
		for (i = 0; i < sw * sh; i++) {	/* over black, as make_labels.py's label(); RGBA to RGB in place */
			unsigned int a = px[i * 4 + 3];
			px[i * 3 + 0] = (unsigned char)((px[i * 4 + 0] * a + 127) / 255);
			px[i * 3 + 1] = (unsigned char)((px[i * 4 + 1] * a + 127) / 255);
			px[i * 3 + 2] = (unsigned char)((px[i * 4 + 2] * a + 127) / 255);
		}
		*rgb = px; *w = (int)sw; *h = (int)sh;
		ok = 0;
	}
	simplewebp_unload(wp);
	if (bp.at > pl_webp_peak) pl_webp_peak = (unsigned int)bp.at;
	return ok;
}

/* The scan cut to fill the label (make_labels.py's label(): scaled so both sides cover it, the
 * middle kept), scaled with a tent filter as wide as a source pixel or an output pixel, whichever
 * is wider; then the ordered dither ahead of the 565 cut. Integers only (LK has no hardware float). */
#define PL_TAPS	16
struct tap { int first, n; uint16_t wt[PL_TAPS]; };	/* weights in 1/16384 */
static struct tap s_tx[PL_LW], s_ty[PL_LH];
static int taps(struct tap *t, int outn, int off, int scaled, int src)
{
	int i;
	int64_t r = src > scaled ? ((int64_t)src * 65536 + scaled - 1) / scaled : 65536;	/* the radius, 1/65536 */
	for (i = 0; i < outn; i++, t++) {
		/* output i is pixel i + off of the scaled picture: its centre in source pixels, 1/65536 */
		int64_t c = ((int64_t)(2 * (i + off) + 1) * src * 65536) / (2 * (int64_t)scaled) - 32768, sum = 0;
		int64_t raw[PL_TAPS];
		int j, lo = (int)((c - r) >> 16), hi = (int)((c + r) >> 16) + 1, k, big = 0, tot = 0;
		t->first = lo < 0 ? 0 : lo;
		t->n = (hi > src - 1 ? src - 1 : hi) - t->first + 1;
		if (t->n < 1 || t->n > PL_TAPS) return -1;
		memset(raw, 0, sizeof raw);
		for (j = lo; j <= hi; j++) {
			int64_t d = (int64_t)j * 65536 - c, wgt = r - (d < 0 ? -d : d);
			if (wgt <= 0) continue;
			k = (j < 0 ? 0 : j > src - 1 ? src - 1 : j) - t->first;
			raw[k] += wgt;
			sum += wgt;
		}
		if (sum <= 0) return -1;
		for (k = 0; k < t->n; k++) {
			t->wt[k] = (uint16_t)((raw[k] * 16384 + sum / 2) / sum);
			tot += t->wt[k];
			if (t->wt[k] > t->wt[big]) big = k;
		}
		t->wt[big] = (uint16_t)(t->wt[big] + 16384 - tot);	/* the rounding's rest: the sum exactly 1 */
	}
	return 0;
}

int pl_label(const unsigned char *rgb, int w, int h, int shell, unsigned char *out,
	     unsigned char *work, unsigned int workcap)
{
	static const unsigned char bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
	int sw, sh, x, y, k, c;
	unsigned char *o = out + 12;
	if (w < 1 || h < 1 || w > PL_WEBP_SIDE || h > PL_WEBP_SIDE || (unsigned int)PL_LW * h * 3 > workcap) return -1;
	/* the scaled size: the side that fits exactly, the other covered (round, as Python's) */
	if ((int64_t)PL_LW * h >= (int64_t)PL_LH * w) { sw = PL_LW; sh = (int)((2 * (int64_t)h * PL_LW + w) / (2 * (int64_t)w)); }
	else { sh = PL_LH; sw = (int)((2 * (int64_t)w * PL_LH + h) / (2 * (int64_t)h)); }
	if (sw < PL_LW) sw = PL_LW;
	if (sh < PL_LH) sh = PL_LH;
	if (taps(s_tx, PL_LW, (sw - PL_LW) / 2, sw, w) || taps(s_ty, PL_LH, (sh - PL_LH) / 2, sh, h)) return -1;
	for (y = 0; y < h; y++)		/* across: every source row to the label's width */
		for (x = 0; x < PL_LW; x++) {
			const struct tap *t = &s_tx[x];
			const unsigned char *s = rgb + ((size_t)y * w + t->first) * 3;
			for (c = 0; c < 3; c++) {
				uint32_t a = 8192;
				for (k = 0; k < t->n; k++) a += (uint32_t)s[k * 3 + c] * t->wt[k];
				work[((size_t)y * PL_LW + x) * 3 + c] = (unsigned char)(a >> 14);
			}
		}
	for (y = 0; y < PL_LH; y++) {	/* down, then the dither and the cut */
		const struct tap *t = &s_ty[y];
		for (x = 0; x < PL_LW; x++) {
			int v[3], d = bayer[y & 3][x & 3];
			unsigned int p;
			for (c = 0; c < 3; c++) {
				uint32_t a = 8192;
				for (k = 0; k < t->n; k++) a += (uint32_t)work[((size_t)(t->first + k) * PL_LW + x) * 3 + c] * t->wt[k];
				v[c] = (int)(a >> 14) + (c == 1 ? d >> 2 : d >> 1);
				if (v[c] > 255) v[c] = 255;
			}
			p = (unsigned int)(v[0] & 0xF8) << 8 | (unsigned int)(v[1] & 0xFC) << 3 | (unsigned int)v[2] >> 3;
			*o++ = (unsigned char)p;
			*o++ = (unsigned char)(p >> 8);
		}
	}
	memcpy(out, "GART\1\0\0\0", 8);		/* the .ART header: version 1, no flags, the size */
	out[8] = PL_LW & 0xFF; out[9] = PL_LW >> 8; out[10] = PL_LH & 0xFF; out[11] = PL_LH >> 8;
	memcpy(o, "SHEL", 4);			/* the shell's trailer (cart_shells.label_trailer) */
	o[4] = (unsigned char)shell; o[5] = o[6] = o[7] = 0;
	return 0;
}

/* ==== the lists ================================================================================ */

static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static int hex8(const char *s, uint32_t *v)
{
	int i;
	*v = 0;
	for (i = 0; i < 8; i++) {
		int d = hexval(s[i]);
		if (d < 0) return 0;
		*v = *v << 4 | (uint32_t)d;
	}
	return 1;
}
static void sort_u32(uint32_t *a, unsigned int n)
{
	unsigned int gap, i, j;
	for (gap = n / 2; gap; gap /= 2)
		for (i = gap; i < n; i++) {
			uint32_t v = a[i];
			for (j = i; j >= gap && a[j - gap] > v; j -= gap) a[j] = a[j - gap];
			a[j] = v;
		}
}
static void sort_alias(struct pl_alias *a, unsigned int n)
{
	unsigned int gap, i, j;
	for (gap = n / 2; gap; gap /= 2)
		for (i = gap; i < n; i++) {
			struct pl_alias v = a[i];
			for (j = i; j >= gap && a[j - gap].crc > v.crc; j -= gap) a[j] = a[j - gap];
			a[j] = v;
		}
}

/* a small JSON reader: what the index needs, every other value passed over */
struct js { const char *p, *e; };
static void ws(struct js *s) { while (s->p < s->e && (*s->p == ' ' || *s->p == '\n' || *s->p == '\r' || *s->p == '\t')) s->p++; }
static int at(struct js *s, char c) { ws(s); if (s->p < s->e && *s->p == c) { s->p++; return 1; } return 0; }
/* a string: its bytes to out (cap) when it has no escape and fits, else out "" ; -1 bad */
static int jstr(struct js *s, char *out, unsigned int cap)
{
	unsigned int n = 0;
	int plain = 1;
	ws(s);
	if (s->p >= s->e || *s->p != '"') return -1;
	for (s->p++; s->p < s->e && *s->p != '"'; s->p++) {
		if (*s->p == '\\') { plain = 0; if (++s->p >= s->e) return -1; }
		if (out && n + 1 < cap) out[n] = *s->p;
		n++;
	}
	if (s->p >= s->e) return -1;
	s->p++;
	if (out) out[plain && n < cap ? n : 0] = 0;
	return 0;
}
static int jskip(struct js *s, int depth)
{
	char close;
	ws(s);
	if (s->p >= s->e) return -1;
	if (*s->p == '"') return jstr(s, 0, 0);
	if (*s->p != '{' && *s->p != '[') {	/* a number, true, false, null */
		const char *b = s->p;
		while (s->p < s->e && *s->p != ',' && *s->p != '}' && *s->p != ']' && *s->p != ' ' && *s->p != '\n' &&
		       *s->p != '\r' && *s->p != '\t') s->p++;
		return s->p > b ? 0 : -1;
	}
	if (depth > 16) return -1;
	close = *s->p == '{' ? '}' : ']';
	s->p++;
	if (at(s, close)) return 0;
	for (;;) {
		if (close == '}' && (jstr(s, 0, 0) || !at(s, ':'))) return -1;
		if (jskip(s, depth + 1)) return -1;
		if (at(s, ',')) continue;
		return at(s, close) ? 0 : -1;
	}
}

static void add_main(struct pl_lists *l, uint32_t crc) { if (l->nmain < l->cmain) l->main[l->nmain++] = crc; }
static void add_alias(struct pl_lists *l, uint32_t crc, const char *key)
{
	if (l->nalias >= l->calias) return;
	l->alias[l->nalias].crc = crc;
	strcpy(l->alias[l->nalias].key, key);
	l->nalias++;
}

/* {"<key>": {"support-texture": "GBA/support-texture/<key>.png", "crcs": ["<CRC>", ...], ...}, ...} */
int pl_lists_index(struct pl_lists *l, const char *json, unsigned int n)
{
	struct js s;
	char key[sizeof l->alias[0].key], path[128], field[24], want[128];
	l->nmain = l->nalias = l->ncode = 0;
	s.p = json; s.e = json + n;
	if (!at(&s, '{')) return -1;
	if (at(&s, '}')) return 0;
	for (;;) {
		uint32_t crcs[64], v;
		unsigned int nc = 0, i;
		int scan = 0;
		if (jstr(&s, key, sizeof key) || !at(&s, ':')) return -1;
		ws(&s);
		if (s.p < s.e && *s.p == '{') {
			s.p++;
			if (!at(&s, '}'))
				for (;;) {
					if (jstr(&s, field, sizeof field) || !at(&s, ':')) return -1;
					ws(&s);
					if (!strcmp(field, "support-texture") && s.p < s.e && *s.p == '"') {
						if (jstr(&s, path, sizeof path)) return -1;
						snprintf(want, sizeof want, "GBA/support-texture/%s.png", key);
						scan = key[0] && !strcmp(path, want);
					} else if (!strcmp(field, "crcs") && s.p < s.e && *s.p == '[') {
						s.p++;
						if (!at(&s, ']'))
							for (;;) {
								char c[12];
								if (jstr(&s, c, sizeof c)) return -1;
								if (strlen(c) == 8 && hex8(c, &v) && nc < 64) crcs[nc++] = v;
								if (at(&s, ',')) continue;
								if (!at(&s, ']')) return -1;
								break;
							}
					} else if (jskip(&s, 2)) return -1;
					if (at(&s, ',')) continue;
					if (!at(&s, '}')) return -1;
					break;
				}
		} else if (jskip(&s, 1)) return -1;
		if (scan) {	/* an entry with a GBA label scan: its CRC, and the patched games' CRCs */
			if (strlen(key) == 8 && hex8(key, &v)) add_main(l, v);
			for (i = 0; i < nc; i++) add_alias(l, crcs[i], key);
		}
		if (at(&s, ',')) continue;
		if (!at(&s, '}')) return -1;
		break;
	}
	sort_u32(l->main, l->nmain);
	sort_alias(l->alias, l->nalias);
	return 0;
}

static int in_main(const struct pl_lists *l, uint32_t crc)
{
	unsigned int lo = 0, hi = l->nmain;
	while (lo < hi) {
		unsigned int m = (lo + hi) / 2;
		if (l->main[m] == crc) return 1;
		if (l->main[m] < crc) lo = m + 1; else hi = m;
	}
	return 0;
}
static int code_ok(const char *p, const char *e)
{
	int i;
	if (e - p < 5) return 0;
	for (i = 0; i < 4; i++) if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'A' && p[i] <= 'Z'))) return 0;
	return p[4] == '-' || p[4] == '"' || p[4] == ' ';
}
static const char *skip_ws(const char *p, const char *e) { while (p < e && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; return p; }

/* serial "AGB-AXVE-USA" ... rom ( crc 1234ABCD: make_labels.py's serial_crcs, each code's first
 * cart with a scan, the codes in the order the list first names them */
int pl_lists_serials(struct pl_lists *l, const char *dat, unsigned int n)
{
	const char *p = dat, *e = dat + n;
	unsigned int i, k;
	l->ncode = 0;
	p = skip_ws(p, e);
	if (e - p < 10 || memcmp(p, "clrmamepro", 10)) return -1;
	for (; e - p > 8; p++) {
		const char *q, *code;
		uint32_t crc;
		if (memcmp(p, "serial \"", 8)) continue;
		for (q = p + 8; q < e && *q >= 'A' && *q <= 'Z'; q++) ;
		if (q == p + 8 || q >= e || *q != '-') continue;
		q++;
		if (e - q >= 2 && q[0] == 'P' && q[1] == '-' && code_ok(q + 2, e)) q += 2;
		else if (!code_ok(q, e)) continue;
		code = q;
		for (q += 4; q < e && *q != '"'; q++) ;
		q = skip_ws(q + 1, e);
		if (e - q < 5 || memcmp(q, "rom (", 5)) continue;
		q = skip_ws(q + 5, e);
		if (e - q < 12 || memcmp(q, "crc ", 4) || !hex8(q + 4, &crc)) continue;
		for (k = 0; k < l->ncode && memcmp(l->codes[k].code, code, 4); k++) ;
		if (k == l->ncode) {
			if (l->ncode >= l->ccode) continue;
			memcpy(l->codes[k].code, code, 4);
			l->codes[k].crc = 0;
			l->ncode++;
		}
		if (!l->codes[k].crc && crc && in_main(l, crc)) l->codes[k].crc = crc;
	}
	for (i = k = 0; i < l->ncode; i++) if (l->codes[i].crc) l->codes[k++] = l->codes[i];	/* those with a scan */
	l->ncode = k;
	return 0;
}

static int path_of(char *path, unsigned int cap, const char *key)
{
	static const char hex[] = "0123456789ABCDEF";
	unsigned int n = (unsigned int)snprintf(path, cap, "/GBA/support-texture/");
	if (n + 6 > cap) return 0;
	for (; *key; key++) {	/* a key's characters outside the URL's own, escaped */
		unsigned char c = (unsigned char)*key;
		int plain = alnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
		if (n + (plain ? 1 : 3) + 6 > cap) return 0;
		if (plain) path[n++] = (char)c;
		else { path[n++] = '%'; path[n++] = hex[c >> 4]; path[n++] = hex[c & 15]; }
	}
	memcpy(path + n, ".webp", 6);
	return 1;
}
static int rank(char c) { return c == 'J' ? 0 : c == 'E' ? 1 : c == 'P' ? 2 : 3; }

int pl_lookup(const struct pl_lists *l, uint32_t crc, const unsigned char *code, char *path, unsigned int cap)
{
	char key[12];
	unsigned int lo = 0, hi = l->nalias, i;
	int r;
	if (in_main(l, crc)) { snprintf(key, sizeof key, "%08X", (unsigned int)crc); return path_of(path, cap, key); }
	while (lo < hi) {	/* a patched game or fan translation slot lists */
		unsigned int m = (lo + hi) / 2;
		if (l->alias[m].crc < crc) lo = m + 1; else hi = m;
	}
	if (lo < l->nalias && l->alias[lo].crc == crc) return path_of(path, cap, l->alias[lo].key);
	/* the code's own first cart, then the same game's in another region, Japan's first */
	for (r = -1; r < 4; r++)
		for (i = 0; i < l->ncode; i++) {
			const struct pl_code *k = &l->codes[i];
			if (memcmp(k->code, code, 3) || (r < 0) != (k->code[3] == (char)code[3]) || (r >= 0 && rank(k->code[3]) != r))
				continue;
			snprintf(key, sizeof key, "%08X", (unsigned int)k->crc);
			return path_of(path, cap, key);
		}
	return 0;
}

#ifndef PICO_LABELS_TEST
/* ==== the console ============================================================================== */
#include <platform.h>		/* current_time */
#include <lib/zlib.h>		/* crc32 */
#include "fat_wr.h"
#include "gba_sd_save.h"
#include "gba_boxart_sd.h"
#include "pico_libmem.h"
#include "pico_clock.h"
#include "rom_archive.h"
#include "../../platform/common/pico/pico_netsvc.h"

extern void *ayaneo_import_arena(unsigned int *size);
extern int gba_menu_boxart_has(int i);
extern void gba_menu_boxart_forget_one(int i);	/* gba_snes_menu.c: game i's art read again */
extern void gba_menu_art_forget(void);		/* gba_snes_menu.c: all art read again */

#define DIR		"/gammaos/labels"
#define ART_HOST	"art.slot-cfw.fyi"
#define DB_HOST		"raw.githubusercontent.com"
#define DB_PATH		"/libretro/libretro-database/master/metadat/serial/Nintendo%20-%20Game%20Boy%20Advance.dat"
#define NET_MS		45000u		/* online after Wi-Fi is turned on, at most */
#define ANSWER_MS	120000u		/* an answer, at most */
#define LIST_DAYS	7
#define MISS_DAYS	30
#define MISS_MAX	4096
#define CRC_STEP	(256u << 10)	/* the CRC's reads, a frame */
/* the import memory (16 MB; the menu's art index and PNG import use it only while the art loads,
 * never on the shelf, so nothing here outlives the shelf): the answers at its top 4 MB, as
 * pico_scrape.c had them (a request cut short may still write there a moment) */
#define M_DEC		0u		/* PL_DEC_CAP: 8 MB */
#define M_DEC_CAP	PL_DEC_CAP
#define M_LISTS		(8u << 20)	/* 1 MB */
#define M_ART		(9u << 20)	/* PL_ART_BYTES */
#define M_CRC		((9u << 20) + (256u << 10))	/* CRC_STEP */
#define M_TMP		(19u << 19)	/* 1.5 MB: PL_LW * 1024 * 3 */
#define M_TMP_CAP	(3u << 19)
#define M_ANS		(12u << 20)
#define M_ANS_CAP	(4u << 20)

struct miss { uint32_t crc, size, name, day; };	/* a game that found no label, and when */
enum { L_IDLE, L_NEXT, L_CRC, L_LOOK, L_NET, L_INDEX, L_SERIALS, L_FETCH };
static struct {
	int st, after;			/* L_*; L_NET's next */
	int read, pending;		/* the card's pending.dat read this power on; work is due */
	int ours, seen;			/* Wi-Fi turned on by this work; Wi-Fi on (or starting) in this work */
	int partial;			/* the lists without the serial list: a miss is not kept */
	int lists;			/* 0 not loaded, 1 loaded, 2 loaded and too old */
	int asked, fails;		/* a request of ours is out; failed downloads in a row */
	unsigned int t0;		/* the wait's start, ms */
	unsigned short q[PICO_GAMES_MAX];
	int nq, at, done;
	uint32_t crc, off, size;
	unsigned char code[4];
	char path[160];
	struct pl_lists l;
	struct miss *miss;
	unsigned int nmiss;
} L;

static unsigned char *mem(unsigned int off)
{
	unsigned int sz = 0;
	unsigned char *a = (unsigned char *)ayaneo_import_arena(&sz);
	return a && sz >= M_ANS + M_ANS_CAP ? a + off : 0;
}
static unsigned int now_ms(void) { return (unsigned int)current_time(); }
static uint32_t today(void)
{
	long long t = pico_clock_is_set() ? pico_clock_utc() : 0;
	return t > 0 ? (uint32_t)(t / 86400) : 0;
}
static uint32_t name_hash(const char *s)
{
	uint32_t h = 2166136261u;
	for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
	return h;
}
static void pending_put(fat_vol *v, int on)
{
	L.pending = on;
	fat_wr_mkpath(v, DIR);
	gba_sd_write_named(v, DIR, "pending", "dat", on ? "1" : "0", 1);
}

/* ---- the misses: /gammaos/labels/miss.dat, "GLMS", 1, then the entries ---- */
static void miss_load(fat_vol *v)
{
	unsigned char *b;
	uint32_t n, i, cnt;
	L.nmiss = 0;
	if (!L.miss) L.miss = (struct miss *)malloc(8 + MISS_MAX * sizeof *L.miss);
	if (!L.miss) return;
	b = (unsigned char *)L.miss;
	n = gba_sd_read_named(v, DIR, "miss", "dat", b, 8 + MISS_MAX * sizeof *L.miss);
	if (n < 8 || memcmp(b, "GLMS", 4) || b[4] != 1) return;
	cnt = rd32(b + 4) >> 8;
	if (cnt > MISS_MAX || 8 + cnt * sizeof *L.miss > n) return;
	memmove(b, b + 8, cnt * sizeof *L.miss);
	for (i = 0; i < cnt; i++)	/* those past their 30 days go (with no clock, all are kept) */
		if (!today() || today() - L.miss[i].day < MISS_DAYS) L.miss[L.nmiss++] = L.miss[i];
}
static int miss_known(const gba_rom_entry *r, int by_crc)
{
	uint32_t h = name_hash(r->name);
	unsigned int i;
	for (i = 0; i < L.nmiss; i++)
		if (L.miss[i].size == r->size && (by_crc ? L.miss[i].crc == L.crc : L.miss[i].name == h)) return 1;
	return 0;
}
static int miss_add(fat_vol *v, const gba_rom_entry *r)
{
	unsigned char *b;
	int rc;
	if (!L.miss || !today()) return 0;	/* (no clock: no date to keep) */
	if (L.nmiss >= MISS_MAX) { memmove(L.miss, L.miss + 1, --L.nmiss * sizeof *L.miss); }
	L.miss[L.nmiss].crc = L.crc; L.miss[L.nmiss].size = r->size;
	L.miss[L.nmiss].name = name_hash(r->name); L.miss[L.nmiss].day = today();
	L.nmiss++;
	b = (unsigned char *)L.miss;	/* the header in front for the write, then the entries back */
	memmove(b + 8, b, L.nmiss * sizeof *L.miss);
	memcpy(b, "GLMS\1", 5);
	b[5] = (unsigned char)L.nmiss; b[6] = (unsigned char)(L.nmiss >> 8); b[7] = (unsigned char)(L.nmiss >> 16);
	fat_wr_mkpath(v, DIR);
	rc = gba_sd_write_named(v, DIR, "miss", "dat", b, 8 + L.nmiss * sizeof *L.miss);
	memmove(b, b + 8, L.nmiss * sizeof *L.miss);
	return rc;
}

/* ---- the lists: /gammaos/labels/lists.dat, "GLLS", 1, the day, the counts, the three lists ---- */
static void lists_mem(void)
{
	unsigned char *m = mem(M_LISTS);
	L.l.main = (uint32_t *)m;
	L.l.alias = (struct pl_alias *)(m + (64u << 10));
	L.l.codes = (struct pl_code *)(m + (512u << 10));
	L.l.cmain = (64u << 10) / sizeof *L.l.main;
	L.l.calias = (448u << 10) / sizeof *L.l.alias;
	L.l.ccode = (512u << 10) / sizeof *L.l.codes;
}
/* (read and written through the decoder's memory: a request cut short may still be writing the top) */
static int lists_load(fat_vol *v)
{
	unsigned char *b = mem(M_DEC);
	uint32_t n, day, nm, na, nc;
	lists_mem();
	n = gba_sd_read_named(v, DIR, "lists", "dat", b, M_DEC_CAP);
	if (n < 24 || memcmp(b, "GLLS\1", 5)) return 0;
	day = rd32(b + 8); nm = rd32(b + 12); na = rd32(b + 16); nc = rd32(b + 20);
	if (nm > L.l.cmain || na > L.l.calias || nc > L.l.ccode ||
	    24 + nm * sizeof *L.l.main + na * sizeof *L.l.alias + nc * sizeof *L.l.codes != n) return 0;
	b += 24;
	memcpy(L.l.main, b, nm * sizeof *L.l.main); b += nm * sizeof *L.l.main;
	memcpy(L.l.alias, b, na * sizeof *L.l.alias); b += na * sizeof *L.l.alias;
	memcpy(L.l.codes, b, nc * sizeof *L.l.codes);
	L.l.nmain = nm; L.l.nalias = na; L.l.ncode = nc;
	for (n = 0; n < na; n++) L.l.alias[n].key[sizeof L.l.alias[n].key - 1] = 0;
	return today() && today() - day >= LIST_DAYS ? 2 : 1;	/* (with no clock: as it is) */
}
static int lists_store(fat_vol *v)
{
	unsigned char *b = mem(M_DEC), *p = b + 24;
	uint32_t hdr[4];
	hdr[0] = today(); hdr[1] = L.l.nmain; hdr[2] = L.l.nalias; hdr[3] = L.l.ncode;
	memcpy(b, "GLLS\1\0\0\0", 8);
	memcpy(b + 8, hdr, 16);
	memcpy(p, L.l.main, L.l.nmain * sizeof *L.l.main); p += L.l.nmain * sizeof *L.l.main;
	memcpy(p, L.l.alias, L.l.nalias * sizeof *L.l.alias); p += L.l.nalias * sizeof *L.l.alias;
	memcpy(p, L.l.codes, L.l.ncode * sizeof *L.l.codes); p += L.l.ncode * sizeof *L.l.codes;
	fat_wr_mkpath(v, DIR);
	return gba_sd_write_named(v, DIR, "lists", "dat", b, (uint32_t)(p - b));
}

/* ---- the network ---- */
static int online(void)
{
	struct netsvc_status ns;
	netsvc_get(&ns);
	if (ns.state == NETSVC_ONLINE) L.seen = 1;
	return ns.state == NETSVC_ONLINE;
}
static void wifi_back(void)
{
	if (L.asked) { netsvc_http_abort(); L.asked = 0; }
	if (L.ours) { netsvc_wifi_off_soon(); L.ours = 0; }	/* (no wait: a game starts at once) */
}
/* a download into the top of the import memory: 1 done (*body, *len; release it), 0 waiting, -1
 * failed (404 as -2: no such scan) */
static int fetch(const char *host, const char *path, const unsigned char **body, unsigned int *len)
{
	unsigned int status = 0;
	int r;
	if (!L.asked) {	/* (L.t0: when this download was due) */
		if (netsvc_http_busy() ||	/* another's request (RetroAchievements) first */
		    netsvc_http_begin_into(host, path, 1, 0, 0, mem(M_ANS), M_ANS_CAP) != 0)
			return online() && now_ms() - L.t0 < ANSWER_MS ? 0 : -1;
		L.asked = 1; L.t0 = now_ms();
		return 0;
	}
	r = netsvc_http_poll(&status, body, len, 0);
	if (r == 0 && now_ms() - L.t0 < ANSWER_MS) return 0;
	/* (the slot freed for the next request, ours or another's; a 200 the caller frees) */
	if (r == 0) netsvc_http_abort(); else if (r == -1 || (r == 1 && status != 200)) netsvc_http_release();
	L.asked = 0;
	if (r == 1 && status == 200) return 1;
	return r == 1 && status == 404 ? -2 : -1;
}

/* the work ends: done, or given up (the next drive tries again) */
static void end(fat_vol *v)
{
	wifi_back();
	L.st = L_IDLE;
	pending_put(v, 0);
}

static int start(fat_vol *v, const gba_rom_entry *roms, int nrom)
{
	char one[1][33];
	int i;
	if (netsvc_wifi_off_pending()) return 0;	/* our last Wi-Fi off not done yet: the next frame */
	L.nq = L.at = L.done = 0;
	L.lists = 0; L.fails = 0; L.partial = 0;
	{	/* Wi-Fi on or starting at the start: this work never turns it on */
		struct netsvc_status ns;
		netsvc_get(&ns);
		L.seen = ns.state != NETSVC_OFF;
	}
	if (!mem(0) || netsvc_saved_names(one, 1) < 1) { end(v); return 0; }
	miss_load(v);
	for (i = 0; i < nrom && i < PICO_GAMES_MAX; i++)
		if (roms[i].type == GBA_CONSOLE_GBA && !gba_menu_boxart_has(i) && !miss_known(&roms[i], 0))
			L.q[L.nq++] = (unsigned short)i;
	if (!L.nq) { end(v); return 0; }
	/* Wi-Fi on now, not at the first look-up: its start, scan and join take seconds, the
	 * checksums run meanwhile */
	if (!L.seen && !L.ours) { netsvc_wifi(1); L.ours = 1; }
	L.st = L_NEXT;
	return 1;
}

/* game g's label from the scan in the answer: 0 written, -2 a scan that is no use, -1 the card */
static int make(fat_vol *v, const gba_rom_entry *r, const unsigned char *b, unsigned int n)
{
	unsigned char *rgb, *art = mem(M_ART);
	char dir[160];
	const char *home;
	int w, h;
	if (pl_webp(b, n, mem(M_DEC), M_DEC_CAP, &rgb, &w, &h) || pl_label(rgb, w, h, pl_shell(L.code), art, mem(M_TMP), M_TMP_CAP))
		return -2;
	gba_boxart_dir(r, dir, sizeof dir);	/* beside the game, else in GammaOS's own box art folder */
	fat_wr_mkpath(v, dir);
	if (gba_sd_write_named(v, dir, r->name, "ART", art, PL_ART_BYTES) == 0) return 0;
	home = gba_boxart_home_dir(r->type);
	if (!home) return -1;
	fat_wr_mkpath(v, home);
	return gba_sd_write_named(v, home, r->name, "ART", art, PL_ART_BYTES) == 0 ? 0 : -1;
}

int pico_labels_tick(fat_vol *v, const gba_rom_entry *roms, int nrom, int may_run)
{
	const gba_rom_entry *r;
	const unsigned char *body;
	unsigned int len;
	int k;
	if (!v) return 0;
	if (!L.read) {	/* a power off cut the last work short: it carries on */
		char b = 0;
		L.read = 1;
		L.pending = gba_sd_read_named(v, DIR, "pending", "dat", (unsigned char *)&b, 1) == 1 && b == '1';
	}
	if (!may_run) { pico_labels_leave(); return 0; }
	if (L.st == L_IDLE) return L.pending ? start(v, roms, nrom) : 0;
	r = &roms[L.q[L.at < L.nq ? L.at : 0]];
	switch (L.st) {
	case L_NEXT:
		if (L.at >= L.nq) { end(v); return 1; }
		if (miss_known(r, 0)) { L.at++; L.done++; return 1; }
		memset(L.code, 0, sizeof L.code);
		{
			unsigned char hd[0xC0];
			if (gba_sd_rom_head(v, r, hd, sizeof hd) == sizeof hd) memcpy(L.code, hd + 0xAC, 4);
		}
		L.crc = 0; L.off = 0;
		if (r->arc) {	/* an archive's directory has it */
			if (gba_rom_identity(v, r, &L.size, &L.crc) != RA_OK) { L.at++; L.done++; return 1; }
			L.st = L_LOOK;
		} else L.st = L_CRC;
		return 0;
	case L_CRC: {
		fat_file f;
		uint32_t n = r->size - L.off < CRC_STEP ? r->size - L.off : CRC_STEP;
		f.v = v; f.first_clus = r->first_clus; f.size = r->size; f.ex_nofat = r->ex_nofat;
		if (n && fat_read(&f, L.off, mem(M_CRC), n) != n) { L.at++; L.done++; L.st = L_NEXT; return 1; }
		L.crc = (uint32_t)crc32(L.crc, mem(M_CRC), n);
		L.off += n;
		if (L.off >= r->size) { L.size = r->size; L.st = L_LOOK; }
		return 0;
	}
	case L_LOOK:
		if (miss_known(r, 1)) { L.at++; L.done++; L.st = L_NEXT; return 1; }
		if (!L.lists) L.lists = lists_load(v);
		if (L.lists != 1) { L.st = L_NET; L.after = L_INDEX; L.t0 = now_ms(); return 0; }
		if (!pl_lookup(&L.l, L.crc, L.code, L.path, sizeof L.path)) {
			if (!L.partial && miss_add(v, r)) { end(v); return 1; }
			L.at++; L.done++; L.st = L_NEXT;
			return 1;
		}
		L.st = online() ? L_FETCH : L_NET; L.after = L_FETCH; L.t0 = now_ms();
		return 0;
	case L_NET: {
		struct netsvc_status ns;
		netsvc_get(&ns);
		if (ns.state == NETSVC_ONLINE) { L.seen = 1; L.st = L.after; L.t0 = now_ms(); return 0; }
		/* turned on once, only when it was off from the start */
		if (ns.state == NETSVC_OFF && !L.ours && !L.seen) { netsvc_wifi(1); L.ours = 1; L.t0 = now_ms(); return 0; }
		/* (off after it was on, or a few seconds after it was turned on: the player turned it off) */
		if (ns.state == NETSVC_FAILED || (ns.state == NETSVC_OFF && (L.seen || now_ms() - L.t0 > 3000u)) ||
		    now_ms() - L.t0 > NET_MS) {
			end(v);
			return 1;
		}
		return 0;
	}
	case L_INDEX:	/* slot's index, then libretro's serial list: the lists made again */
	case L_SERIALS:
		k = L.st == L_INDEX ? fetch(ART_HOST, "/index.json", &body, &len) : fetch(DB_HOST, DB_PATH, &body, &len);
		if (!k) return 0;
		if (k == 1) {
			lists_mem();
			if (L.st == L_INDEX) k = pl_lists_index(&L.l, (const char *)body, len) == 0 && L.l.nmain ? 1 : -1;
			else k = pl_lists_serials(&L.l, (const char *)body, len) == 0 ? 1 : -1;
			netsvc_http_release();
		}
		if (k == 1 && L.st == L_INDEX) { L.st = L_SERIALS; L.t0 = now_ms(); return 0; }
		if (k == 1) {
			if (lists_store(v)) { end(v); return 1; }
			L.lists = 1;
		} else {	/* no new lists: the old ones, when there are */
			L.lists = lists_load(v) ? 1 : 0;	/* (a failed load leaves the lists in memory as they are) */
			/* no serial list and no old lists: slot's new index alone, by CRC; not kept, so the
			 * next drive asks again */
			if (!L.lists && L.st == L_SERIALS) { L.l.ncode = 0; L.lists = 1; L.partial = 1; }
			if (!L.lists) { end(v); return 1; }
		}
		L.st = L_LOOK;
		return 0;
	case L_FETCH:
		k = fetch(ART_HOST, L.path, &body, &len);
		if (!k) return 0;
		if (k == 1) {
			k = make(v, r, body, len);
			netsvc_http_release();
			if (k == -1) { end(v); return 1; }	/* the card takes no write */
			if (k == 0) gba_menu_boxart_forget_one(L.q[L.at]);	/* its cart drawn with it */
		}
		if (k == -2) { if (miss_add(v, r)) { end(v); return 1; } }
		if (k == -1) {	/* the download failed: this game another time */
			if (++L.fails >= 3) { end(v); return 1; }
		} else L.fails = 0;
		L.at++; L.done++; L.st = L_NEXT;
		return 1;
	}
	return 0;
}

void pico_labels_drive_end(fat_vol *v)
{
	gba_menu_art_forget();	/* the computer may have written labels: the shelf reads them afresh, and they stay */
	pending_put(v, 1);
}

void pico_labels_leave(void)
{
	wifi_back();
	L.st = L_IDLE;	/* (pending kept: the shelf carries on) */
}

int pico_labels_progress(int *done, int *total)
{
	if (L.st == L_IDLE) return 0;
	*done = L.done; *total = L.nq;
	return 1;
}
#endif
