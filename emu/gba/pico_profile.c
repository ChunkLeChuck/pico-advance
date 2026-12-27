/*
 * pico_profile.c - the players' profiles (pico_profile.h).
 *
 * /gammaos/profiles.txt: "active=<id>", "next=<id>", then a line a profile, "<id> <name>", Default
 * (id 0) first. Ids are never used twice: a deleted profile's folder stays on the card, and a new
 * profile never finds it.
 */
#include <string.h>
#include <printf.h>
#include <kernel/thread.h>
#include "pico_profile.h"
#include "pico_i18n.h"
#include "fat_wr.h"

#define LIST_DIR	"/gammaos"
#define LIST_NAME	"profiles.txt"

static fat_vol *s_vol;
static unsigned int s_id[PROF_MAX], s_next = 1;
static char s_name[PROF_MAX][PROF_NAME + 1];
static int s_n = 1, s_cur;
static char s_pre[24];		/* "/profiles/<id>" of the profile in use; empty for Default */

/* a profile's own places, under the card's top (the rest is shared). gba/settings.bin: a card from
 * an older build kept the settings there, read when settings.bin is missing; a new profile must
 * not read them */
static const char *const k_own[] = { "saves", "states", "gammaos/settings.bin", "gammaos/controls", "gammaos/ra",
				     "gammaos/playtime.txt", "gammaos/recent.txt", "gammaos/favorites.txt",
				     "gba/settings.bin" };

const char *pico_profile_path(const char *path, char *buf, int cap)
{
	const char *p = path;
	unsigned i;
	if (!s_pre[0] || !path) return path;
	while (*p == '/') p++;
	for (i = 0; i < sizeof k_own / sizeof k_own[0]; i++) {
		size_t n = strlen(k_own[i]);
		if (strncasecmp(p, k_own[i], n) || (p[n] && p[n] != '/')) continue;
		/* too long for buf: a place no file is in (a '?' is no FAT name), never Default's file */
		if (snprintf(buf, (size_t)cap, "%s/%s", s_pre, p) >= cap) return "/profiles/?";
		return buf;
	}
	return path;
}

/* a typed name: no spaces at its ends, PROF_NAME characters at most, printable ASCII; 0 if empty */
static int name_clean(const char *in, char *out)
{
	int n = 0;
	while (*in == ' ') in++;
	for (; *in && n < PROF_NAME; in++) out[n++] = (*in >= 32 && *in < 127) ? *in : ' ';
	while (n && out[n - 1] == ' ') n--;
	out[n] = 0;
	return n;
}

static int list_write(void)
{
	char t[64 + PROF_MAX * (PROF_NAME + 12)];
	int n, i;
	if (!s_vol) return -1;
	n = snprintf(t, sizeof t, "active=%u\nnext=%u\n", s_id[s_cur], s_next);
	for (i = 0; i < s_n; i++) n += snprintf(t + n, sizeof t - (size_t)n, "%u %s\n", s_id[i], s_name[i]);
	fat_wr_mkpath(s_vol, LIST_DIR);
	return fat_wr_put(s_vol, LIST_DIR, LIST_NAME, t, (uint32_t)n) == 0 ? 0 : -1;
}

void pico_profile_load(fat_vol *v)
{
	static char t[1024];	/* (boot only: off the small boot stacks) */
	char *line, *nl;
	unsigned int active = 0, top = 0, next = 0;
	fat_file f;
	uint32_t n = 0;
	int i, ok = 0;
	s_vol = v;
	s_n = 1; s_id[0] = 0; s_name[0][0] = 0; s_cur = 0; s_next = 1; s_pre[0] = 0;
	/* twice: a read failing once would start another player's console as Default */
	for (i = 0; i < 2 && !ok && v; i++) {
		if (fat_open(v, LIST_DIR "/" LIST_NAME, &f) != 0) continue;
		n = f.size < sizeof t - 1 ? f.size : (uint32_t)sizeof t - 1;
		ok = fat_read(&f, 0, t, n) == n;
	}
	if (!ok) return;
	t[n] = 0;
	for (line = t; line && *line; line = nl) {
		unsigned int id = 0;
		char *p = line;
		nl = strchr(line, '\n');
		if (nl) *nl++ = 0;
		if (nl && nl - line >= 2 && nl[-2] == '\r') nl[-2] = 0;
		if (!strncmp(p, "active=", 7)) { for (p += 7; *p >= '0' && *p <= '9'; p++) active = active * 10u + (unsigned)(*p - '0'); continue; }
		if (!strncmp(p, "next=", 5)) { for (p += 5; *p >= '0' && *p <= '9'; p++) next = next * 10u + (unsigned)(*p - '0'); continue; }
		if (*p < '0' || *p > '9') continue;
		for (; *p >= '0' && *p <= '9'; p++) id = id * 10u + (unsigned)(*p - '0');
		if (*p == ' ') p++;
		else if (*p) continue;
		if (id == 0) { name_clean(p, s_name[0]); continue; }
		for (i = 1; i < s_n && s_id[i] != id; i++) ;
		if (i < s_n || s_n >= PROF_MAX || !name_clean(p, s_name[s_n])) continue;
		s_id[s_n++] = id;
		if (id > top) top = id;
	}
	s_next = next > top ? next : top + 1;	/* never a deleted profile's id again */
	for (i = 0; i < s_n; i++) if (s_id[i] == active) s_cur = i;
	if (s_id[s_cur]) snprintf(s_pre, sizeof s_pre, "/profiles/%u", s_id[s_cur]);
}

int pico_profile_count(void) { return s_n; }
const char *pico_profile_name(int i)
{
	if (i < 0 || i >= s_n) return "";
	return s_name[i][0] ? s_name[i] : tr("Default");
}
int pico_profile_current(void) { return s_cur; }

int pico_profile_add(const char *name)
{
	char d[24];
	fat_dir dir;
	int k;
	if (!s_vol || s_n >= PROF_MAX || !name_clean(name, s_name[s_n])) return -1;
	/* an id whose folder is on the card (a deleted profile's, or a list lost) is not used again */
	for (k = 0; k < 100; k++, s_next++) {
		snprintf(d, sizeof d, "/profiles/%u", s_next);
		if (fat_opendir(s_vol, d, &dir) != 0) break;
	}
	s_id[s_n++] = s_next++;
	if (list_write() == 0) return 0;
	s_n--; s_next--;
	return -1;
}

int pico_profile_rename(int i, const char *name)
{
	char was[PROF_NAME + 1];
	if (i < 0 || i >= s_n) return -1;
	memcpy(was, s_name[i], sizeof was);
	if (!name_clean(name, s_name[i])) { memcpy(s_name[i], was, sizeof was); return -1; }
	if (list_write() == 0) return 0;
	memcpy(s_name[i], was, sizeof was);
	return -1;
}

int pico_profile_remove(int i)
{
	unsigned int id;
	char nm[PROF_NAME + 1];
	int k;
	if (i <= 0 || i >= s_n || i == s_cur) return -1;
	id = s_id[i];
	memcpy(nm, s_name[i], sizeof nm);
	for (k = i; k < s_n - 1; k++) { s_id[k] = s_id[k + 1]; memcpy(s_name[k], s_name[k + 1], sizeof s_name[0]); }
	s_n--;
	if (s_cur > i) s_cur--;
	if (list_write() == 0) return 0;
	for (k = s_n; k > i; k--) { s_id[k] = s_id[k - 1]; memcpy(s_name[k], s_name[k - 1], sizeof s_name[0]); }
	s_id[i] = id; memcpy(s_name[i], nm, sizeof nm);
	s_n++;
	if (s_cur >= i) s_cur++;
	return -1;
}

int pico_profile_switch(int i)
{
	extern void ayaneo_resume_clear(void), ayaneo_menu_settings_persist(void), ayaneo_settings_persist_flush(void);
	extern void card_writer_flush(void) __attribute__((weak));
	int was = s_cur;
	if (i < 0 || i >= s_n || i == s_cur) return -1;
	/* the profile in use keeps what is still to be written: its places stay the same until the
	 * restart (s_pre); its next start lands on the shelf, as after a power off from the shelf */
	ayaneo_resume_clear();
	ayaneo_menu_settings_persist();
	ayaneo_settings_persist_flush();
	if (card_writer_flush) card_writer_flush();
	s_cur = i;
	if (list_write() != 0) { s_cur = was; return -1; }
	pico_shelf_restart();
	return 0;
}

void pico_shelf_restart(void)
{
	extern void mtk_wdt_restart(void), mtk_arch_reset(char mode);
	extern void netsvc_wifi(int on), pico_bt_power_off_if_on(void), ayaneo_sd_guard_stable(void);
	/* the radios off, as at a power off: a restart may leave CONNSYS powered, and Wi-Fi's start
	 * at the next boot loads its firmware again (into a running chip: wedged until a power cut).
	 * Wi-Fi's switch stays as it was (/gammaos/net): it comes back on at the next start. */
	netsvc_wifi(0);
	pico_bt_power_off_if_on();
	fat_wr_hold(1);			/* no card write halfway (box art, the saved networks) at the reset */
	/* the reset reads as a crash to the card's boot guard (ayaneo_blackbox.c): this run was a
	 * stable one, or two quick switches would boot Android */
	ayaneo_sd_guard_stable();
	mtk_wdt_restart();
	mtk_arch_reset(1);
	for (;;) ;
}
