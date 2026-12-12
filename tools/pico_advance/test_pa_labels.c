/* The console's label maker (emu/gba/pico_labels.c, its desk part) on a PC, with the sanitizers:
 *   test_pa_labels self                    the shells, the lists, the look-ups
 *   test_pa_labels label <scan> <out.art>  a WebP scan to its label (test_labels.py compares it)
 *   test_pa_labels fuzz <n> <seed> <scan>...  n broken copies of the scans through the decoder; the
 *                                          index and serial readers on broken lists too
 * PA_BREAK=1 breaks the self check on purpose (it must fail). */
#define PICO_LABELS_TEST
#include "../../emu/gba/pico_labels.c"

#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("   FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static unsigned char *slurp(const char *p, unsigned int *n)
{
	FILE *f = fopen(p, "rb");
	unsigned char *b;
	long sz;
	if (!f) return 0;
	fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
	b = (unsigned char *)malloc(sz > 0 ? (size_t)sz : 1);
	*n = (unsigned int)fread(b, 1, (size_t)sz, f);
	fclose(f);
	return b;
}

static uint32_t s_main[1024];
static struct pl_alias s_alias[64];
static struct pl_code s_codes[256];
static void lists_init(struct pl_lists *l)
{
	memset(l, 0, sizeof *l);
	l->main = s_main; l->alias = s_alias; l->codes = s_codes;
	l->cmain = 1024; l->calias = 64; l->ccode = 256;
}

static const char k_index[] =
	"{\"0000000A\":{\"box-3D\":\"GBA/box-3D/0000000A.png\",\"look\":{\"bg\":[1,2,{\"x\":null}],\"t\":true},"
	"\"support-texture\":\"GBA/support-texture/0000000A.png\",\"name\":\"A \\\"quoted\\\" game\"},\n"
	"  \"0000000B\" : { \"support-texture\" : \"GBA/support-texture/0000000B.png\" , \"aka\" : [ ] } ,\n"
	"\"000000C0\":{\"support-texture\":\"SNES/support-texture/000000C0.png\"},\n"
	"\"000000D0\":{\"support-texture\":\"GBA/support-texture/somewhere-else.png\"},\n"
	"\"my-hack\":{\"support-texture\":\"GBA/support-texture/my-hack.png\",\"crcs\":[\"1234ABCD\",\"bad\",\"0000FFFF\"]},\n"
	"\"no-scan\":{\"crcs\":[\"55555555\"]},\n"
	"\"0000000E\":{\"support-texture\":\"GBA/support-texture/0000000E.png\",\"platform\":\"GBA\"}}";
static const char k_serials[] =
	"clrmamepro (\n\tname \"Nintendo - Game Boy Advance\"\n)\n\n"
	"game (\n\tserial \"AGB-AXVJ-JPN\"\n\trom (\n\t\tcrc 00000099\n\t)\n)\n"	/* no scan */
	"game (\n\tserial \"AGB-AXVP-EUR\"\n\trom (\n\t\tcrc 0000000B\n\t)\n)\n"
	"game (\n\tserial \"AGB-AXVE-USA\"\n\trom (\n\t\tcrc 0000000A\n\t)\n)\n"
	"game (\n\tserial \"AGB-AXVJ-JPN\"\n\trom (\n\t\tcrc 0000000E\n\t)\n)\n"	/* J's scan, named later */
	"game (\n\tserial \"AGB-P-BPEE-USA\"\n\trom (\n\t\tcrc 0000000B\n\t)\n)\n"
	"game (\n\tserial \"AGB-AXVD-NOE\"\n\trom (\n\t\tcrc 0000000A\n\t)\n)\n"
	"game (\n\tserial \"AGB-AXVX\"\n\trom (\n\t\tcrc 0000000A\n\t)\n)\n"
	"game (\n\tserial \"agb-ZZZE-USA\"\n\trom (\n\t\tcrc 0000000A\n\t)\n)\n";	/* lower case: not a serial */

static void self(int brk)
{
	struct pl_lists l;
	char p[160];
	lists_init(&l);
	/* the shells: cart_shells.py's shell_of */
	CHECK(pl_shell((const unsigned char *)"AXVE") == 1);
	CHECK(pl_shell((const unsigned char *)"BPEJ") == 3);
	CHECK(pl_shell((const unsigned char *)"U32J") == 6);
	CHECK(pl_shell((const unsigned char *)"KYGE") == 8);
	CHECK(pl_shell((const unsigned char *)"KYGJ") == 0);
	CHECK(pl_shell((const unsigned char *)"RZWJ") == 10);
	CHECK(pl_shell((const unsigned char *)"RZWE") == 9);
	CHECK(pl_shell((const unsigned char *)"MSKE") == 11);
	CHECK(pl_shell((const unsigned char *)"msk\0") == 0);
	CHECK(pl_shell((const unsigned char *)"\0\0\0\0") == 0);
	CHECK(pl_shell((const unsigned char *)"A-VE") == 0);
	/* the index */
	CHECK(pl_lists_index(&l, k_index, sizeof k_index - 1) == 0);
	CHECK(l.nmain == 3 && l.main[0] == 0xA && l.main[1] == 0xB && l.main[2] == 0xE);
	CHECK(l.nalias == 2 && l.alias[0].crc == 0xFFFF && !strcmp(l.alias[1].key, "my-hack"));
	CHECK(pl_lists_index(&l, "[1,2]", 5) == -1);
	CHECK(pl_lists_index(&l, k_index, sizeof k_index - 3) == -1);	/* cut short */
	CHECK(pl_lists_index(&l, k_index, sizeof k_index - 1) == 0);
	/* the serials */
	CHECK(pl_lists_serials(&l, "<html>", 6) == -1);
	CHECK(pl_lists_serials(&l, k_serials, sizeof k_serials - 1) == 0);
	CHECK(l.ncode == 6);	/* AXVJ AXVP AXVE BPEE AXVD AXVX */
	CHECK(l.ncode >= 1 && !memcmp(l.codes[0].code, "AXVJ", 4) && l.codes[0].crc == 0xE);	/* its first named, then its scan */
	/* the look-ups: the CRC, a patched game, the code, the code in another region (J, E, P, others) */
	CHECK(pl_lookup(&l, 0xB, (const unsigned char *)"ZZZZ", p, sizeof p) && !strcmp(p, "/GBA/support-texture/0000000B.webp"));
	CHECK(pl_lookup(&l, 0x1234ABCD, (const unsigned char *)"\0\0\0", p, sizeof p) && !strcmp(p, "/GBA/support-texture/my-hack.webp"));
	CHECK(!pl_lookup(&l, 0x55555555, (const unsigned char *)"\0\0\0", p, sizeof p));
	CHECK(pl_lookup(&l, 1, (const unsigned char *)"AXVE", p, sizeof p) && !strcmp(p, "/GBA/support-texture/0000000A.webp"));
	CHECK(pl_lookup(&l, 1, (const unsigned char *)"AXVF", p, sizeof p) && !strcmp(p, "/GBA/support-texture/0000000E.webp"));
	CHECK(pl_lookup(&l, 1, (const unsigned char *)"AXVJ", p, sizeof p) && !strcmp(p, "/GBA/support-texture/0000000E.webp"));
	CHECK(pl_lookup(&l, 1, (const unsigned char *)"BPEE", p, sizeof p) && !strcmp(p, "/GBA/support-texture/0000000B.webp"));
	CHECK(!pl_lookup(&l, 1, (const unsigned char *)"ZZZE", p, sizeof p));
	/* a key with characters outside the URL's own, escaped */
	CHECK(path_of(p, sizeof p, "a b/\xC3\xA9") && !strcmp(p, "/GBA/support-texture/a%20b%2F%C3%A9.webp"));
	CHECK(!path_of(p, 30, "a-long-key-that-does-not-fit"));
	if (brk) CHECK(pl_shell((const unsigned char *)"AXVE") == 2);
}

static unsigned char s_arena[PL_DEC_CAP], s_work[PL_LW * PL_WEBP_SIDE * 3], s_art[PL_ART_BYTES];

static int label(const char *in, const char *out)
{
	unsigned int n;
	unsigned char *b = slurp(in, &n), *rgb;
	int w, h, r;
	FILE *f;
	if (!b) return 2;
	r = pl_webp(b, n, s_arena, sizeof s_arena, &rgb, &w, &h);
	free(b);	/* the pixels are in the arena, not in the scan */
	if (r) { printf("decode failed\n"); return 1; }
	if (pl_label(rgb, w, h, 3, s_art, s_work, sizeof s_work)) { printf("label failed\n"); return 1; }
	f = fopen(out, "wb");
	if (!f) return 2;
	fwrite(s_art, 1, sizeof s_art, f);
	fclose(f);
	printf("%dx%d peak %u\n", w, h, pl_webp_peak);
	return 0;
}

static uint32_t s_rng;
static uint32_t rnd(void) { s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5; return s_rng; }
/* a broken copy: bytes changed, set, cut, or a chunk's length made wrong */
static unsigned int mutate(unsigned char *d, const unsigned char *s, unsigned int n, unsigned int cap)
{
	unsigned int m = n < cap ? n : cap, k, i;
	memcpy(d, s, m);
	switch (rnd() % 6) {
	case 0: for (k = 1 + rnd() % 8; k--; ) d[rnd() % m] ^= (unsigned char)(1u << (rnd() % 8)); break;
	case 1: for (k = 1 + rnd() % 32; k--; ) d[rnd() % m] = (unsigned char)rnd(); break;
	case 2: m = 1 + rnd() % m; break;
	case 3: i = rnd() % 4; if (m >= 20) { d[16 + i] = (unsigned char)rnd(); } break;	/* the VP8 chunk's length */
	case 4: if (m > 30) { i = 20 + rnd() % 10; d[i] = (unsigned char)rnd(); } break;	/* the frame header */
	default: for (k = 1 + rnd() % 4; k--; ) { i = rnd() % m; d[i] = (unsigned char)(rnd() % 3 == 0 ? 0 : 0xFF); } break;
	}
	return m;
}

static int fuzz(int iters, uint32_t seed, int nf, char **files)
{
	static unsigned char buf[PL_WEBP_MAX + 64];
	unsigned char *src[256];
	unsigned int len[256], i;
	int k, ok = 0, bad = 0;
	struct pl_lists l;
	char *t;
	s_rng = seed ? seed : 1;
	if (nf > 256) nf = 256;
	for (k = 0; k < nf; k++) if (!(src[k] = slurp(files[k], &len[k]))) return 2;
	pl_test_malloc = 1;	/* each decoder block, and each scan, in a malloc of its own size */
	for (k = 0; k < iters; k++) {
		int f = (int)(rnd() % (unsigned)nf), w, h;
		unsigned char *rgb, *in;
		unsigned int n = mutate(buf, src[f], len[f], sizeof buf);
		/* a small arena now and then: every allocation failure path */
		unsigned int cap = rnd() % 8 == 0 ? rnd() % (1u << 20) : sizeof s_arena;
		if (!(in = (unsigned char *)malloc(n))) return 2;
		memcpy(in, buf, n);
		if (pl_webp(in, n, s_arena, cap, &rgb, &w, &h) == 0) {
			ok++;
			if (pl_label(rgb, w, h, 0, s_art, s_work, sizeof s_work)) bad++;
		}
		pl_test_free_all();
		free(in);
	}
	pl_test_malloc = 0;
	/* the list readers on broken copies of the fixtures */
	t = (char *)malloc(sizeof k_index + sizeof k_serials);
	if (!t) return 2;
	for (k = 0; k < iters; k++) {
		unsigned int n;
		lists_init(&l);
		n = mutate((unsigned char *)t, (const unsigned char *)k_index, sizeof k_index - 1, sizeof k_index);
		pl_lists_index(&l, t, n);
		n = mutate((unsigned char *)t, (const unsigned char *)k_serials, sizeof k_serials - 1, sizeof k_serials);
		pl_lists_serials(&l, t, n);
		for (i = 0; i < 4; i++) { char p[64]; pl_lookup(&l, rnd() % 16, (const unsigned char *)"AXVE", p, sizeof p); }
	}
	free(t);
	for (k = 0; k < nf; k++) free(src[k]);
	printf("   %d broken scans: %d still decoded, %d labels failed\n", iters, ok, bad);
	return bad ? 1 : 0;
}

int main(int argc, char **argv)
{
	if (argc >= 2 && !strcmp(argv[1], "self")) {
		const char *b = getenv("PA_BREAK");
		self(b && *b == '1');
		printf("   %s\n", fails ? "self check failed" : "self check passed");
		return fails ? 1 : 0;
	}
	if (argc == 4 && !strcmp(argv[1], "label")) return label(argv[2], argv[3]);
	if (argc >= 5 && !strcmp(argv[1], "fuzz")) return fuzz(atoi(argv[2]), (uint32_t)strtoul(argv[3], 0, 10), argc - 4, argv + 4);
	fprintf(stderr, "usage: test_pa_labels self | label <scan> <out.art> | fuzz <n> <seed> <scan>...\n");
	return 2;
}
