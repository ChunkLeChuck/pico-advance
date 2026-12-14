/*
 * pico_lk_update.c - Pico Advance installs a newer copy of itself from the card, so an update needs
 * the card alone (the setup's "Update the card", or the card's files copied over USB drive mode).
 *
 * The release's card files hold the bootloader that SP Flash Tool writes (/gammaos/lk.img, 2 MB)
 * and a note on it (/gammaos/lk.sha256: its SHA-256 in hex, a space, its LK_VER_TAG). At the SD
 * gate each boot reads only the note. When the note's build is newer than the one running (the
 * commit date in LK_VER_TAG), the image is read, checked (2 MB, the note's SHA-256, an LK image
 * header named "lk", the note's tag inside it) and written to lk_a and lk_b: the slot misc does
 * not mark active first. Each slot is read first (already the image: left alone), written in
 * 256 KB steps with the watchdog kept, read back and compared; a mismatch is written once more.
 * Then the caller restarts the console into the new build. Not replaced: a build newer than the
 * card's or one of changes not committed (test builds; for a test of an OLDER build, take
 * lk.sha256 off the card). Below 20 % battery, not charging, it waits for a later start.
 * On a failure the boot goes on with the build running, after a message.
 *
 * When USB drive mode ends on the shelf, the note is read the same way: a newer build (the image
 * 2 MB, the battery as above) restarts the console, and that start installs it.
 *
 * The risk left: power lost while the second slot is written. The order does not make that safe
 * (whether the preloader falls back to the other slot is unknown, and misc is not changed here);
 * a console that then does not start needs the setup's install on the console, as before. A write takes about a
 * second.
 */
#include <string.h>
#include <debug.h>
#include <arch/ops.h>
#include <kernel/thread.h>
#include "fat_ro.h"
#include "pico_version.h"
#include "pico_lk_update.h"
#include "pico_profile.h"

#define LKU_IMG     "/gammaos/lk.img"
#define LKU_NOTE    "/gammaos/lk.sha256"
#define LKU_SIZE    0x200000u
#define LKU_STEP    0x40000u
#define LKU_IMG_PA  0x50000000u	/* the GBA arena: unused until the emulator thread starts */
#define LKU_BACK_PA 0x50200000u
#define LKU_MIN_PCT 20		/* the battery below which, not charging, the update waits */

extern long partition_read(const char *part, long long off, unsigned char *buf, unsigned long len);
extern long partition_write(const char *part, long long off, unsigned char *buf, unsigned long len);
extern unsigned long long partition_get_size_by_name(const char *part);
extern int sha256(unsigned char *data, unsigned long data_len, unsigned char *output_hash);
extern const char *get_suffix(void);
extern void mtk_wdt_restart(void);
extern void ayaneo_display_prepare(void);
extern void ayaneo_fill(unsigned int *buf, unsigned int pitch_w, int x, int y, int w, int h, unsigned int argb);
extern int ayaneo_text(unsigned int *buf, unsigned int pitch_w, int x, int y, int scale, unsigned int argb, const char *s);
extern unsigned int *ayaneo_canvas_back(unsigned int *pitch_w, unsigned int *W, unsigned int *H);
extern void ayaneo_canvas_present(void);
extern int gba_battery_pct(int *charging);

static int lku_hex(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* The first LK_VER_TAG in b (pre: the project and "-", 7 to 12 hex digits, "-", 14 digits, "-",
 * 14 digits): its commit date as a number (YYYYMMDDhhmmss) and, in *at and *len, where it is;
 * 0 when there is none */
static unsigned long long lku_tag(const char *b, unsigned n, const char *pre, unsigned k, unsigned *at, unsigned *len)
{
	unsigned i, j, h;
	for (i = 0; i + k + 37 <= n; i++) {
		unsigned long long d = 0;
		if (b[i] != pre[0] || memcmp(b + i, pre, k) != 0) continue;
		for (j = i + k, h = 0; j < n && h <= 12 && lku_hex((unsigned char)b[j]) >= 0; j++) h++;
		if (h < 7 || h > 12 || j + 30 > n || b[j] != '-') continue;
		for (j++, h = 0; h < 14 && b[j] >= '0' && b[j] <= '9'; j++, h++) d = d * 10 + (unsigned)(b[j] - '0');
		if (h != 14 || b[j] != '-') continue;
		for (j++, h = 0; h < 14 && j < n && b[j] >= '0' && b[j] <= '9'; j++) h++;
		if (h != 14) continue;
		if (at) *at = i;
		if (len) *len = j - i;
		return d;
	}
	return 0;
}

static void lku_screen(const char *l1, const char *l2)
{
	static int up;
	unsigned int pitch, W, H, *buf;
	if (!up) { ayaneo_display_prepare(); up = 1; }
	buf = ayaneo_canvas_back(&pitch, &W, &H);
	ayaneo_fill(buf, pitch, 0, 0, (int)W, (int)H, 0xFF000000u);
	ayaneo_text(buf, pitch, (int)W / 2 - (int)strlen(l1) * 12, (int)H / 2 - 48, 3, 0xFFFFFFFFu, l1);
	ayaneo_text(buf, pitch, (int)W / 2 - (int)strlen(l2) * 8, (int)H / 2 + 16, 2, 0xFFA0A8B0u, l2);
	ayaneo_canvas_present();
}

static void lku_wait(unsigned ms)
{
	for (; ms >= 500; ms -= 500) { mtk_wdt_restart(); thread_sleep(500); }
	mtk_wdt_restart();
}

/* the slot into back; 0 on success */
static int lku_read(const char *part, unsigned char *back)
{
	unsigned off;
	arch_clean_invalidate_cache_range((addr_t)back, LKU_SIZE);
	for (off = 0; off < LKU_SIZE; off += LKU_STEP) {
		mtk_wdt_restart();
		if (partition_read(part, off, back + off, LKU_STEP) != (long)LKU_STEP) return -1;
	}
	return 0;
}

/* img onto the slot: 0 it was already there, 1 written and read back the same, < 0 failed */
static int lku_slot(const char *part, unsigned char *img, unsigned char *back)
{
	unsigned off;
	int tries;
	if (partition_get_size_by_name(part) != LKU_SIZE) return -1;
	if (lku_read(part, back) == 0 && memcmp(back, img, LKU_SIZE) == 0) return 0;
	for (tries = 0; tries < 2; tries++) {
		for (off = 0; off < LKU_SIZE; off += LKU_STEP) {
			mtk_wdt_restart();
			if (partition_write(part, off, img + off, LKU_STEP) != (long)LKU_STEP) break;
		}
		if (off == LKU_SIZE && lku_read(part, back) == 0 && memcmp(back, img, LKU_SIZE) == 0) return 1;
		dprintf(CRITICAL, "lk-update: %s did not read back the same (try %d)\n", part, tries + 1);
	}
	return -2;
}

/* The card's note (into note, cap bytes): its build's date when that build is newer than this one
 * and this one is not a build of changes not committed (a test build: never replaced), else 0.
 * want: the note's SHA-256; *k: the length of the tag's project and "-"; *nat, *nlen: where the
 * note's tag is. */
static unsigned long long lku_newer(fat_vol *v, char *note, unsigned cap, unsigned char *want, unsigned *k,
				    unsigned *nat, unsigned *nlen)
{
	const char *tag = pico_lk_tag(), *dash = strchr(tag, '-');
	unsigned long long mine, theirs;
	unsigned n, i;
	fat_file f;

	if (!dash || fat_open(v, LKU_NOTE, &f) != 0) return 0;
	*k = (unsigned)(dash - tag) + 1;
	n = fat_read(&f, 0, note, cap - 1);
	note[n] = 0;
	for (i = 0; i < 32; i++) {
		int hi = lku_hex((unsigned char)note[2 * i]), lo = hi < 0 ? -1 : lku_hex((unsigned char)note[2 * i + 1]);
		if (lo < 0) break;
		want[i] = (unsigned char)(hi << 4 | lo);
	}
	mine = lku_tag(tag, (unsigned)strlen(tag), tag, *k, 0, 0);
	theirs = i == 32 && n > 65 ? lku_tag(note + 65, n - 65, tag, *k, nat, nlen) : 0;
	*nat += 65;
	if (!mine || !theirs) {
		dprintf(CRITICAL, "lk-update: no build date (running %llu, card %llu)\n", mine, theirs);
		return 0;
	}
	if (theirs <= mine) return 0;	/* the usual case: the card's build is this one or older */
	{
		const char *c = pico_commit();
		if (c[0] && c[strlen(c) - 1] == '+') return 0;
	}
	dprintf(CRITICAL, "lk-update: the card has a newer build (%llu > %llu)\n", theirs, mine);
	return theirs;
}

/* a write cut by an empty battery can leave the console needing the setup's install: below
 * LKU_MIN_PCT, not charging, the update waits (the battery's level, else -1) */
static int lku_battery_low(void)
{
	int chg = 0, pct = gba_battery_pct(&chg);
	return !chg && pct < LKU_MIN_PCT ? pct : -1;
}

void pico_lk_update_after_drive(fat_vol *v)
{
	extern void ayaneo_resume_clear(void), ayaneo_menu_settings_persist(void), ayaneo_settings_persist_flush(void);
	extern void card_writer_flush(void) __attribute__((weak));
	static char note[160];
	unsigned char want[32];
	unsigned k = 0, nat = 0, nlen = 0;
	fat_file f;
	int chg;

	if (!lku_newer(v, note, sizeof note, want, &k, &nat, &nlen)) return;
	/* the battery above the floor, charging or not: the cable is still in here, and is often
	 * pulled while the start writes */
	if (gba_battery_pct(&chg) < LKU_MIN_PCT) {
		dprintf(CRITICAL, "lk-update: after the drive, battery below %d%% - no restart\n", LKU_MIN_PCT);
		return;
	}
	/* the image as big as it must be (all of it is checked at the start: the memory to read it
	 * into is the running game arena's here) */
	if (fat_open(v, LKU_IMG, &f) != 0 || f.size != LKU_SIZE) {
		dprintf(CRITICAL, "lk-update: after the drive, no whole %s - no restart\n", LKU_IMG);
		return;
	}
	dprintf(CRITICAL, "lk-update: after the drive - restarting to install it\n");
	ayaneo_resume_clear();		/* (the next start on the shelf, as after a power off from it) */
	ayaneo_menu_settings_persist();
	ayaneo_settings_persist_flush();
	if (card_writer_flush) card_writer_flush();
	lku_screen("An update is on the card", "Restarting to install it...");
	lku_wait(1500);
	pico_shelf_restart();
}

int pico_lk_update(fat_vol *v)
{
	unsigned char *img = (unsigned char *)LKU_IMG_PA, *back = (unsigned char *)LKU_BACK_PA, want[32], got[32];
	static char note[160];
	const char *tag = pico_lk_tag();
	const char *first, *second;
	unsigned long long theirs;
	unsigned k = 0, nat = 0, nlen = 0, iat = 0, ilen = 0;
	fat_file f;
	int a, b, pct;

	theirs = lku_newer(v, note, sizeof note, want, &k, &nat, &nlen);
	if (!theirs) return 0;
	if ((pct = lku_battery_low()) >= 0) {
		dprintf(CRITICAL, "lk-update: battery %d%%, not charging - later\n", pct);
		lku_screen("Charge the console to update", "The update on the card installs at a start above 20%.");
		lku_wait(4000);
		return 0;
	}
	if (fat_open(v, LKU_IMG, &f) != 0 || f.size != LKU_SIZE || fat_read(&f, 0, img, LKU_SIZE) != LKU_SIZE) {
		lku_screen("The update on the card is incomplete", "Update the card with Pico Advance Setup again.");
		lku_wait(5000);
		return -1;
	}
	mtk_wdt_restart();
	sha256(img, LKU_SIZE, got);
	{	/* built at run time: the image signer scans the LK for this magic as a header */
		volatile unsigned m = 0x58880000u;
		m |= 0x1688u;
		if (memcmp(got, want, 32) != 0 || *(const unsigned *)img != m || memcmp(img + 8, "lk", 3) != 0 ||
		    lku_tag((const char *)img, LKU_SIZE, tag, k, &iat, &ilen) != theirs || ilen != nlen ||
		    memcmp(img + iat, note + nat, nlen) != 0) {
			dprintf(CRITICAL, "lk-update: the card's image does not match its note\n");
			lku_screen("The update on the card is damaged", "Update the card with Pico Advance Setup again.");
			lku_wait(5000);
			return -1;
		}
	}
	arch_clean_cache_range((addr_t)img, LKU_SIZE);
	lku_screen("Updating Pico Advance", "Do not switch the console off.");
	first = strcmp(get_suffix(), "_b") == 0 ? "lk_a" : "lk_b";	/* the slot not marked active first */
	second = first[3] == 'a' ? "lk_b" : "lk_a";
	a = lku_slot(first, img, back);
	b = a >= 0 ? lku_slot(second, img, back) : -1;
	dprintf(CRITICAL, "lk-update: %s %d, %s %d\n", first, a, second, b);
	if (a < 0 || b < 0) {
		lku_screen("The update did not finish", "Install on the console with Pico Advance Setup.");
		lku_wait(8000);
		return -1;
	}
	if (a == 0 && b == 0) return 0;	/* both held it already: no restart (no loop) */
	lku_screen("Pico Advance is updated", "Restarting...");
	lku_wait(1000);
	return 1;
}
