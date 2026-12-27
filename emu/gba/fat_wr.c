/* Minimal FAT16/FAT32 write support - see fat_wr.h. exFAT volumes are handed to fat_exfat.c. */
#include "fat_wr.h"
#include "fat_exfat.h"
#include <string.h>	/* strrchr */
#include <printf.h>	/* snprintf */
#include "pico_profile.h"	/* a path of a profile's own: its place (pico_profile_path) */

static char up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{ return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v)
{ p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static int rsec(fat_vol *v, uint32_t lba, uint8_t *b) { return v->rd(v->ctx, lba, 1, b) == 1 ? 0 : -1; }
static int wsec(fat_vol *v, uint32_t lba, const uint8_t *b) { return v->wr(v->ctx, lba, 1, b) == 1 ? 0 : -1; }
static uint32_t clus_lba(fat_vol *v, uint32_t n) { return v->data_start + (n - 2) * v->sec_per_clus; }
static uint32_t eoc(fat_vol *v) { return v->is_fat32 ? 0x0FFFFFFFu : 0xFFFFu; }

/* A read or write that fails ends the operation with an error. Space whose entry may be on the card,
 * or still there, stays taken then: the next file must never get it. */
#define FAT_ERR 0xFFFFFFFFu     /* get_fat: the FAT cannot be read (no cluster has this number) */

/* --- write-back cache of one FAT#0 sector (see fat_vol.fatw_*) ------------- */
/* Flush the cached FAT sector to ALL FAT copies (they are mirrors). */
static int fatw_flush(fat_vol *v)
{
	if (v->fatw_valid && v->fatw_dirty) {
		unsigned f;
		uint32_t rel = v->fatw_sec - v->fat_start;          /* sector index within a FAT */
		for (f = 0; f < v->num_fats; f++)
			if (wsec(v, v->fat_start + (uint32_t)f * v->fat_sectors + rel, v->fatw_buf) != 0)
				return -1;
		v->fatw_dirty = 0;
	}
	return 0;
}
/* Make abssec (a FAT#0 LBA) the cached sector, flushing a dirty prior one. */
static int fatw_load(fat_vol *v, uint32_t abssec)
{
	if (v->fatw_valid && v->fatw_sec == abssec) return 0;
	if (fatw_flush(v) != 0) return -1;
	if (rsec(v, abssec, v->fatw_buf) != 0) { v->fatw_valid = 0; return -1; }
	v->fatw_sec = abssec; v->fatw_valid = 1;
	return 0;
}
/* raw FAT entry (masked); EOC returned as-is (>= eoc threshold) */
static uint32_t get_fat(fat_vol *v, uint32_t n)
{
	uint32_t bo = v->is_fat32 ? n * 4u : n * 2u;
	uint32_t off = bo % 512u;
	if (fatw_load(v, v->fat_start + bo / 512u) != 0) return FAT_ERR;
	return v->is_fat32 ? (rd32(v->fatw_buf + off) & 0x0FFFFFFFu) : rd16(v->fatw_buf + off);
}

/* update a FAT entry: modify only the cached FAT#0 sector; fatw_flush mirrors
 * it to every FAT copy, so a run of allocations costs a couple of writes total. */
static int set_fat(fat_vol *v, uint32_t n, uint32_t val)
{
	uint32_t bo = v->is_fat32 ? n * 4u : n * 2u;
	uint32_t off = bo % 512u;
	if (n >= v->total_clusters + 2u) return -1;   /* (from a damaged entry: its place is not in the FAT) */
	if (fatw_load(v, v->fat_start + bo / 512u) != 0) return -1;
	if (v->is_fat32) wr32(v->fatw_buf + off, (rd32(v->fatw_buf + off) & 0xF0000000u) | (val & 0x0FFFFFFFu));
	else             wr16(v->fatw_buf + off, (uint16_t)val);
	v->fatw_dirty = 1;
	return 0;
}

/* Claim a free cluster (FAT==0), mark EOC, optionally link prev->new. 0 = full, or an error.
 * hint (optional): scan starts there and is advanced past the claimed cluster so
 * a run of allocations is linear instead of rescanning from cluster 2 each time
 * (that was O(n^2) FAT-sector reads, the main cost of a multi-cluster save). The
 * hint is only valid within a single monotonic allocation run (no frees), where
 * every cluster below it is already used or just claimed, so none is skipped. */
static uint32_t alloc_clus_h(fat_vol *v, uint32_t prev, uint32_t *hint)
{
	uint32_t n = (hint && *hint >= 2u) ? *hint : 2u;
	for (; n < v->total_clusters + 2u; n++) {
		uint32_t e = get_fat(v, n);
		if (e == FAT_ERR) return 0;	/* (with the card out, not every cluster of it is tried) */
		if (e == 0) {
			if (set_fat(v, n, eoc(v)) != 0) return 0;
			if (prev >= 2 && set_fat(v, prev, n) != 0) return 0;
			if (hint) *hint = n + 1u;
			return n;
		}
	}
	return 0;
}
static uint32_t alloc_clus(fat_vol *v) { return alloc_clus_h(v, 0, 0); }

static void free_chain(fat_vol *v, uint32_t c)
{
	uint32_t hops = 0;
	while (c >= 2 && c < v->total_clusters + 2u) {
		uint32_t nx = get_fat(v, c);
		set_fat(v, c, 0);
		if (nx < 2 || nx >= v->total_clusters + 2u) break;
		/* guard against a corrupt/cyclic FAT chain: at most total_clusters hops,
		 * else this would spin forever (kicking the watchdog on every FAT I/O, so
		 * no reset either) and hang the save. */
		if (++hops > v->total_clusters) break;
		c = nx;
	}
}

/* "foo.sav" -> 11-byte padded 8.3 field (uppercased). 0 on ok, -1 if not 8.3. */
static int make_8_3(const char *name, uint8_t out[11])
{
	int i, dot = -1, L = 0, bl, el;
	for (i = 0; i < 11; i++) out[i] = ' ';
	while (name[L]) L++;
	for (i = L - 1; i >= 0; i--) if (name[i] == '.') { dot = i; break; }
	bl = (dot < 0) ? L : dot;
	el = (dot < 0) ? 0 : (L - dot - 1);
	if (bl < 1 || bl > 8 || el > 3) return -1;
	/* a character a short name cannot hold goes the long name way: a space above all, which
	 * the reader takes for the end of the name ("B Game.ART" would come back as "B.ART") */
	for (i = 0; i < L; i++) {
		unsigned char c = (unsigned char)name[i];
		if (i != dot && (c <= ' ' || c >= 0x7F || c == '.' || c == '"' || c == '*' || c == '+' ||
				 c == ',' || c == '/' || c == ':' || c == ';' || c == '<' || c == '=' ||
				 c == '>' || c == '?' || c == '[' || c == '\\' || c == ']' || c == '|'))
			return -1;
	}
	for (i = 0; i < bl; i++) out[i] = (uint8_t)up(name[i]);
	for (i = 0; i < el; i++) out[8 + i] = (uint8_t)up(name[dot + 1 + i]);
	return 0;
}

/* resolve dirpath to (cluster chain head) OR the FAT16 fixed root (cluster 0). */
static int dir_head(fat_vol *v, const char *dirpath, uint32_t *cluster,
		    uint32_t *root_sec, uint32_t *root_left)
{
	fat_dir d;
	if (fat_opendir(v, dirpath, &d) != 0) return -1;
	*cluster = d.cluster; *root_sec = d.root_sec; *root_left = d.root_left;
	return 0;
}

/* ---- directory slot iterator (walks every physical 32B slot in the dir) ---- */
typedef struct {
	fat_vol *v;
	uint32_t cluster;         /* 0 = FAT16 fixed root */
	uint32_t root_sec, root_left;
	uint32_t sec_in_clus;
	int e;                    /* 0..15 within the current sector */
	int have;                 /* sbuf holds cur_lba */
	uint32_t cur_lba;
	uint32_t hops;            /* cluster hops taken (loop guard vs a corrupt chain) */
	uint8_t sbuf[512];
} dir_iter;

static void di_init(dir_iter *it, fat_vol *v, uint32_t cluster, uint32_t root_sec, uint32_t root_left)
{
	it->v = v; it->cluster = cluster; it->root_sec = root_sec; it->root_left = root_left;
	it->sec_in_clus = 0; it->e = 16; it->have = 0; it->cur_lba = 0; it->hops = 0;
}

/* fetch the next physical slot; returns 1 with (lba,off,rec), 0 at end of dir, -1 if the card cannot
 * be read */
static int di_next(dir_iter *it, uint32_t *lba, uint32_t *off, uint8_t **rec)
{
	fat_vol *v = it->v;
	if (it->e >= 16) {                        /* advance to the next sector */
		uint32_t nl;
		if (it->cluster == 0) {
			if (it->root_left == 0) return 0;
			nl = it->root_sec; it->root_sec++; it->root_left--;
		} else {
			if (it->cluster < 2 || it->cluster >= v->total_clusters + 2u) return it->cluster == FAT_ERR ? -1 : 0;
			nl = clus_lba(v, it->cluster) + it->sec_in_clus;
			it->sec_in_clus++;
			if (it->sec_in_clus >= v->sec_per_clus) {
				it->sec_in_clus = 0;
				it->cluster = get_fat(v, it->cluster);
				if (++it->hops > v->total_clusters) return 0;
			}
		}
		if (rsec(v, nl, it->sbuf) != 0) return -1;
		it->cur_lba = nl; it->e = 0; it->have = 1;
	}
	*lba = it->cur_lba; *off = (uint32_t)it->e * 32u; *rec = it->sbuf + it->e * 32;
	it->e++;
	return 1;
}

/* 8.3 field -> dotted ascii name (for comparing short-only entries) */
static void n11_to_name(const uint8_t n11[11], char *out)
{
	int i, k = 0;
	for (i = 0; i < 8 && n11[i] != ' '; i++) out[k++] = (char)n11[i];
	if (n11[8] != ' ') { out[k++] = '.'; for (i = 8; i < 11 && n11[i] != ' '; i++) out[k++] = (char)n11[i]; }
	out[k] = 0;
}

/* Build a unique short 8.3 (BASE~N.EXT) for a long name, avoiding existing shorts. -1: the card
 * cannot be read. */
static int mangle_short(fat_vol *v, uint32_t cluster, uint32_t root_sec, uint32_t root_left,
			const char *name, uint8_t out[11])
{
	int i, dot = -1, L = 0, bl = 0;
	uint8_t base[8], ext[3]; int el = 0;
	int n;
	const char *q;
	while (name[L]) L++;
	for (i = L - 1; i >= 0; i--) if (name[i] == '.') { dot = i; break; }
	/* a character outside ASCII (UTF-8) stands in the short name as one '_' */
	for (q = name; *q && (dot < 0 || q < name + dot) && bl < 6; ) {    /* up to 6 base chars */
		uint32_t c = fat_u8_next(&q);
		if (c == ' ' || c == '.') continue;
		base[bl++] = c < 0x80 ? (uint8_t)up((char)c) : '_';
	}
	if (bl == 0) base[bl++] = 'S';
	if (dot >= 0) for (q = name + dot + 1; *q && el < 3; ) {
		uint32_t c = fat_u8_next(&q);
		if (c != ' ') ext[el++] = c < 0x80 ? (uint8_t)up((char)c) : '_';
	}
	for (n = 1; n <= 999; n++) {                                        /* try BASE~n */
		dir_iter it; uint32_t lba, off; uint8_t *rec; int taken = 0, p, r;
		char tail[6]; int tl = 0, k;
		/* build the 11-byte field */
		for (i = 0; i < 11; i++) out[i] = ' ';
		{ int t = n, digs[4], nd = 0; if (t == 0) digs[nd++] = 0; while (t) { digs[nd++] = t % 10; t /= 10; }
		  tail[tl++] = '~'; for (k = nd - 1; k >= 0; k--) tail[tl++] = (char)('0' + digs[k]); }
		p = bl; if (p + tl > 8) p = 8 - tl;                        /* fit base+~n in 8 */
		for (i = 0; i < p; i++) out[i] = base[i];
		for (i = 0; i < tl; i++) out[p + i] = (uint8_t)tail[i];
		for (i = 0; i < el; i++) out[8 + i] = ext[i];
		/* unique? scan dir shorts */
		di_init(&it, v, cluster, root_sec, root_left);
		while ((r = di_next(&it, &lba, &off, &rec)) > 0) {
			if (rec[0] == 0x00) break;
			if (rec[0] == 0xE5 || rec[11] == 0x0F || (rec[11] & 0x08)) continue;
			{ int m = 1, j; for (j = 0; j < 11; j++) if (rec[j] != out[j]) { m = 0; break; } if (m) { taken = 1; break; } }
		}
		if (r < 0) return -1;
		if (!taken) break;
	}
	return 0;
}

/* Delete the entries (LFN parts + short entry) named `name` in a directory and free their
 * chains: every file but the one starting at cluster `clus` (only = 0, a replace), or that one
 * alone (only = 1, a delete of the file a listing found). `name` is UTF-8, as fat_readdir gives
 * it. -1: the card failed, one of them may be left. */
static int drop_entries(fat_vol *v, uint32_t cluster, uint32_t root_sec, uint32_t root_left,
			const char *name, uint32_t clus, int only)
{
	dir_iter it; uint32_t lba, o; uint8_t *rec, sum = 0;
	uint32_t g_lba[21], g_off[21]; int gn = 0, r;
	uint16_t lfnacc[300]; int lfnlen = 0;
	static const int lo[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
	di_init(&it, v, cluster, root_sec, root_left);
	while ((r = di_next(&it, &lba, &o, &rec)) > 0) {
		if (rec[0] == 0x00) break;
		if (rec[0] == 0xE5) { gn = 0; lfnlen = 0; continue; }
		if (rec[11] == 0x0F) {                       /* LFN part (as in fat_readdir) */
			int seq = rec[0] & 0x1F, cb = (seq - 1) * 13, k;
			if (rec[0] & 0x40) { gn = 0; lfnlen = 0; }
			sum = rec[13];
			if (seq < 1 || seq > 20) continue;
			if (gn < 20) { g_lba[gn] = lba; g_off[gn] = o; gn++; }
			for (k = 0; k < 13; k++) {
				unsigned u = rec[lo[k]] | (rec[lo[k] + 1] << 8);
				if (cb + k < 299) lfnacc[cb + k] = u == 0xFFFF ? 0 : (uint16_t)u;
			}
			if (cb + 13 > lfnlen) lfnlen = cb + 13;
			continue;
		}
		if (rec[11] & 0x08) { gn = 0; lfnlen = 0; continue; }   /* volume label */
		{
			char eff[13]; int k, match;
			uint32_t of = ((uint32_t)rd16(rec + 20) << 16) | rd16(rec + 26);
			if (gn > 0 && sum != fat_lfn_sum(rec)) gn = 0;
			if (gn > 0) match = fat_u16_is(name, lfnacc, lfnlen);
			else { n11_to_name(rec, eff); match = fat_name_eq(name, eff); }
			if (match && (only ? of == clus : of != clus && !(rec[11] & 0x10))) {
				/* a sector at a time, the one with the short entry first: a power cut after it
				 * leaves parts of a name without a file, which every reader skips */
				uint8_t b[512];
				g_lba[gn] = lba; g_off[gn] = o;
				for (k = gn; k >= 0; ) {
					lba = g_lba[k];
					if (rsec(v, lba, b) != 0) return -1;
					for (; k >= 0 && g_lba[k] == lba; k--) b[g_off[k]] = 0xE5;
					if (wsec(v, lba, b) != 0) return -1;
				}
				if (of >= 2) free_chain(v, of);
			}
			gn = 0; lfnlen = 0;
		}
	}
	return r < 0 ? -1 : 0;
}

/* FAT32: the FSINFO free-cluster count is stale after clusters were freed or taken */
static void fsinfo_stale(fat_vol *v)
{
	/* mark it "unknown" (0xFFFFFFFF) so the OS recomputes it rather than trusting a wrong value */
	if (v->is_fat32) {
		uint8_t bs[512];
		if (rsec(v, v->part_lba, bs) == 0) {
			uint16_t fsi = rd16(bs + 0x30);
			if (fsi != 0 && fsi != 0xFFFF && rsec(v, v->part_lba + fsi, bs) == 0) {
				wr32(bs + 488, 0xFFFFFFFFu);   /* free count unknown */
				wr32(bs + 492, 0xFFFFFFFFu);   /* next-free hint unknown */
				wsec(v, v->part_lba + fsi, bs);
			}
		}
	}
}

static int fat_wr_put_i(fat_vol *v, const char *dirpath, const char *name,
			const void *buf, uint32_t len);

/* public entry: run the op, then flush the write-back FAT cache so the FAT is
 * fully persisted before returning (the caller may power off right after). */
static int fat_wr_put_locked(fat_vol *v, const char *dirpath, const char *name,
			     const void *data, uint32_t len);
#ifdef __arm__
#include <kernel/mutex.h>
#include <kernel/thread.h>
static mutex_t s_fat_wr_mtx; static volatile int s_fat_wr_mtx_init;
#endif
/* Every change to the card (a file written or deleted, a folder made) is one critical section:
 * the settings writer, the card writer and the listing's thread may all call in at once, and a
 * folder looked up while another call is rewriting its parent, or two bitmap or FAT caches
 * taking the same free cluster, would leave the card wrong (a second folder of the same name
 * was found made that way). The FAT sector kept from the last change is read again: another mount
 * of the card (Link's, for a game it receives) may have written it since. */
static void wr_lock(fat_vol *v)
{
#ifdef __arm__
	enter_critical_section();
	if (!s_fat_wr_mtx_init) { mutex_init(&s_fat_wr_mtx); s_fat_wr_mtx_init = 1; }
	exit_critical_section();
	mutex_acquire(&s_fat_wr_mtx);
#endif
	if (v) v->fatw_valid = v->fatw_dirty = 0;
}
static void wr_unlock(void)
{
#ifdef __arm__
	mutex_release(&s_fat_wr_mtx);
#endif
}
void fat_wr_hold(int on) { if (on) wr_lock(0); else wr_unlock(); }
/* a whole file write (data clusters + FAT + directory entry) is one critical section: the
 * settings writer thread and the game thread (saves, states) may both call this */
/* the profile in use's place of dirpath/name (pico_profile.h): its folder, or its file in a shared
 * folder (/gammaos/settings.bin); else dirpath */
static const char *own_dir(const char *dirpath, const char *name, char *buf, int cap)
{
	char full[96];
	const char *m = pico_profile_path(dirpath, buf, cap);
	if (m != dirpath) return m;
	/* (a longer name is a game's: never a profile's file in a shared folder) */
	if (snprintf(full, sizeof full, "%s/%s", dirpath, name) >= (int)sizeof full ||
	    pico_profile_path(full, buf, cap) == full) return dirpath;
	*strrchr(buf, '/') = 0;
	return buf;
}
int fat_wr_put(fat_vol *v, const char *dirpath, const char *name, const void *data, uint32_t len)
{
	char mb[256];
	const char *d = own_dir(dirpath, name, mb, sizeof mb);
	int r;
	if (d != dirpath) fat_wr_mkpath(v, d);	/* a profile's folders: made at its first file */
	dirpath = d;
	wr_lock(v);
	r = fat_wr_put_locked(v, dirpath, name, data, len);
	wr_unlock();
	return r;
}
/* delete the file `name` in `dirpath` that starts at cluster `first_clus` (as fat_readdir gave
 * them); nothing else of that name is touched */
int fat_wr_delete(fat_vol *v, const char *dirpath, const char *name, uint32_t first_clus)
{
	uint32_t cluster, root_sec, root_left;
	char mb[256];
	int r = 0;
	if (!v->wr) return -1;
	dirpath = own_dir(dirpath, name, mb, sizeof mb);
	wr_lock(v);
	if (v->is_exfat) r = exfat_wr_delete(v, dirpath, name, first_clus);
	else if (dir_head(v, dirpath, &cluster, &root_sec, &root_left) != 0) r = -3;
	else {
		r = drop_entries(v, cluster, root_sec, root_left, name, first_clus, 1);
		fsinfo_stale(v);
		if (fatw_flush(v) != 0) r = -9;
	}
	wr_unlock();
	return r;
}
static int fat_wr_put_locked(fat_vol *v, const char *dirpath, const char *name,
	       const void *buf, uint32_t len)
{
	int r;
	if (v->is_exfat) return exfat_wr_put(v, dirpath, name, buf, len);
	r = fat_wr_put_i(v, dirpath, name, buf, len);
	if (fatw_flush(v) != 0 && r == 0) r = -9;
	return r;
}
/* The places (lba, offset) of `need` free slots in a row, the directory one cluster longer if it has
 * none (the FAT16 fixed root cannot grow). -1: no place, or the card failed. */
static int find_slots(fat_vol *v, uint32_t cluster, uint32_t root_sec, uint32_t root_left,
		      int need, uint32_t *sl, uint32_t *so)
{
	for (;;) {
		dir_iter it; uint32_t lba, o, last = cluster, nx, nc, k, hops = 0; uint8_t *rec, zb[512];
		int run = 0, r;
		di_init(&it, v, cluster, root_sec, root_left);
		while ((r = di_next(&it, &lba, &o, &rec)) > 0) {
			if (rec[0] != 0x00 && rec[0] != 0xE5) { run = 0; continue; }
			sl[run] = lba; so[run] = o;
			if (++run >= need) return 0;
		}
		if (r < 0 || cluster == 0) return -1;
		while ((nx = get_fat(v, last)) >= 2 && nx < v->total_clusters + 2u && hops++ < v->total_clusters) last = nx;
		if (nx == FAT_ERR || (nc = alloc_clus(v)) == 0) return -1;
		for (k = 0; k < 512u; k++) zb[k] = 0;      /* empty before the directory has it */
		for (k = 0; k < v->sec_per_clus; k++) if (wsec(v, clus_lba(v, nc) + k, zb) != 0) return -1;
		if (set_fat(v, last, nc) != 0) return -1;
	}
}

static int fat_wr_put_i(fat_vol *v, const char *dirpath, const char *name,
			const void *buf, uint32_t len)
{
	const uint8_t *src = buf;
	uint8_t short11[11], sec[512];
	uint32_t cluster, root_sec, root_left, cbytes;
	uint32_t need_clus, first = 0, prev = 0, i, off, nlen;
	int is83, nlfn, need_slots, s;

	if (!v->wr) return -1;
	if (dir_head(v, dirpath, &cluster, &root_sec, &root_left) != 0) return -3;
	cbytes = (uint32_t)v->sec_per_clus * 512u;
	nlen = (uint32_t)fat_u8_units(name);                  /* the long name's length in UTF-16 */
	if (nlen == 0 || nlen > 255) return -2;

	is83 = (make_8_3(name, short11) == 0);
	nlfn = is83 ? 0 : (int)((nlen + 12u) / 13u);          /* 13 chars per LFN entry */
	need_slots = nlfn + 1;
	if (!is83 && mangle_short(v, cluster, root_sec, root_left, name, short11) != 0) return -3;

	/* allocate + write the data chain (linear scan via hint, not O(n^2)) */
	need_clus = len ? (len + cbytes - 1u) / cbytes : 0u;
	{
		uint32_t ahint = 2u;
		for (i = 0; i < need_clus; i++) {
			uint32_t c = alloc_clus_h(v, prev, &ahint);
			if (!c) { if (first) free_chain(v, first); return -4; }   /* disk full */
			if (!first) first = c;
			prev = c;
		}
	}
	off = 0;
	{
		uint32_t c = first;
		while (off < len && c >= 2 && c < v->total_clusters + 2u) {
			uint32_t remain = len - off;
			if (remain >= cbytes) {
				/* Coalesce a run of physically CONTIGUOUS clusters into ONE big
				 * block write straight from the source buffer. The chain was just
				 * allocated with a linear hint so it is typically contiguous; a
				 * 384KB save then writes in a couple of transfers instead of one
				 * per cluster. */
				uint32_t want_clus = remain / cbytes;
				uint32_t cc = c, run = 1, succ = get_fat(v, cc), nsec;
				while (run < want_clus && succ == cc + 1u) {
					cc = succ; run++; succ = get_fat(v, cc);
				}
				nsec = run * (uint32_t)v->sec_per_clus;
				if (v->wr(v->ctx, clus_lba(v, c), nsec, src + off) != nsec) { free_chain(v, first); return -5; }
				off += nsec * 512u;
				c = succ;
			} else {
				/* final partial cluster (tail < one cluster): whole sectors in
				 * bulk, bouncing through the pad buffer only for the last partial
				 * sector. */
				uint32_t base = clus_lba(v, c);
				s = 0;
				while (s < (int)v->sec_per_clus && off < len) {
					uint32_t rem2 = len - off;
					if (rem2 >= 512u) {
						uint32_t maxsec = (uint32_t)v->sec_per_clus - (uint32_t)s;
						uint32_t wantsec = rem2 / 512u;
						uint32_t nsec = wantsec < maxsec ? wantsec : maxsec;
						if (v->wr(v->ctx, base + s, nsec, src + off) != nsec) { free_chain(v, first); return -5; }
						off += nsec * 512u; s += (int)nsec;
					} else {
						uint32_t n = rem2;
						for (i = 0; i < n; i++) sec[i] = src[off + i];
						for (; i < 512u; i++) sec[i] = 0;
						if (wsec(v, base + s, sec) != 0) { free_chain(v, first); return -5; }
						off += n; s++;
					}
				}
				c = get_fat(v, c);
			}
		}
	}

	if (off < len) { free_chain(v, first); return -5; }            /* the FAT could not be read */

	/* The entries: the parts of the long name, the last part first, then the short 8.3 entry, which
	 * has the file. */
	{
		uint8_t ent[21 * 32], *r = ent, cks = fat_lfn_sum(short11);
		uint32_t sl[21], so[21]; int k;
		static const int lo[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
		for (k = 0; k < need_slots * 32; k++) ent[k] = 0;
		for (s = nlfn; s >= 1; s--, r += 32) {
			r[0] = (uint8_t)(s | (s == nlfn ? 0x40 : 0));
			r[11] = 0x0F; r[13] = cks;
			for (k = 0; k < 13; k++) {
				unsigned u; int ci = (s - 1) * 13 + k;
				if (ci < (int)nlen) u = fat_u8_unit_at(name, ci);
				else if (ci == (int)nlen) u = 0x0000; else u = 0xFFFF;
				r[lo[k]] = (uint8_t)(u & 0xff); r[lo[k] + 1] = (uint8_t)(u >> 8);
			}
		}
		for (k = 0; k < 11; k++) r[k] = short11[k];
		r[11] = 0x20;                                 /* archive */
		wr16(r + 20, (uint16_t)(first >> 16));
		wr16(r + 26, (uint16_t)(first & 0xFFFF));
		wr32(r + 28, len);

		if (find_slots(v, cluster, root_sec, root_left, need_slots, sl, so) != 0) { free_chain(v, first); return -7; }
		/* the FAT with the new chain is on the card before an entry has it: a power cut in between
		 * would leave a file of one cluster, and the old one deleted */
		if (fatw_flush(v) != 0) { free_chain(v, first); return -8; }
		/* a sector at a time, the short entry in the last one: a power cut before it leaves parts
		 * of a name without a file, which every reader skips. From here on an error leaves the
		 * chain taken: a write that reports one may be on the card all the same. */
		for (s = 0; s < need_slots; ) {
			uint32_t lba = sl[s];
			if (rsec(v, lba, sec) != 0) return -8;
			for (; s < need_slots && sl[s] == lba; s++)
				for (k = 0; k < 32; k++) sec[so[s] + (uint32_t)k] = ent[s * 32 + k];
			if (wsec(v, lba, sec) != 0) return -8;
		}
	}

	/* Replace: NOW that the new entry is fully on disk, delete any OLD entry
	 * (long or short) with the same name and free its chain. Doing this AFTER
	 * the new write means a power loss at any point leaves the old file intact
	 * (before the new dirent lands) or both entries valid (after) - the save is
	 * never lost to a mid-write crash. The just-written entry is identified by
	 * its data chain head `first` and skipped so we do not delete ourselves. An
	 * empty file has none: it goes too, as on exFAT (each one would stay). */
	s = drop_entries(v, cluster, root_sec, root_left, name, first ? first : 0xFFFFFFFFu, 0);
	fsinfo_stale(v);
	return s != 0 ? -9 : 0;
}

/* ---- directory creation (mkdir -p) - 8.3 names only (saves/states/gba) ---- */

/* Create directory <name> (8.3) in an already-resolved parent, if it is not there. parent_first is
 * the parent dir's first cluster, used for the child's ".." (0 if parent = root). */
static int mkdir_in(fat_vol *v, uint32_t pcluster, uint32_t proot_sec,
		    uint32_t proot_left, uint32_t parent_first, const char *name)
{
	uint8_t s11[11], db[512], *r;
	uint32_t c, lba, o; unsigned zi; int k;
	if (make_8_3(name, s11) != 0) return -1;      /* our dir names are all 8.3 */
	{	/* (looked for here again: the caller does not find it when a read fails) */
		dir_iter it; int i;
		di_init(&it, v, pcluster, proot_sec, proot_left);
		while ((k = di_next(&it, &lba, &o, &r)) > 0 && r[0] != 0x00) {
			for (i = 0; i < 11 && r[i] == s11[i]; i++) ;
			if (i == 11 && (r[11] & 0x18) == 0x10) return 0;
		}
		if (k < 0) return -1;
	}
	c = alloc_clus(v);                             /* content cluster (EOC, unlinked) */
	if (!c) return -2;
	for (k = 0; k < 512; k++) db[k] = 0;           /* zero the whole cluster first */
	for (zi = 0; zi < v->sec_per_clus; zi++)
		if (wsec(v, clus_lba(v, c) + zi, db) != 0) return -3;
	{                                              /* first sector: "." and ".." */
		uint8_t *e0 = db, *e1 = db + 32; int i;
		for (k = 0; k < 512; k++) db[k] = 0;
		for (i = 0; i < 11; i++) e0[i] = ' ';
		e0[0] = '.'; e0[11] = 0x10;
		wr16(e0 + 20, (uint16_t)(c >> 16)); wr16(e0 + 26, (uint16_t)(c & 0xFFFF));
		for (i = 0; i < 11; i++) e1[i] = ' ';
		e1[0] = '.'; e1[1] = '.'; e1[11] = 0x10;
		wr16(e1 + 20, (uint16_t)(parent_first >> 16));
		wr16(e1 + 26, (uint16_t)(parent_first & 0xFFFF));
	}
	if (wsec(v, clus_lba(v, c), db) != 0) return -3;
	/* the parent's entry for this dir, once the FAT with its cluster is on the card */
	if (find_slots(v, pcluster, proot_sec, proot_left, 1, &lba, &o) != 0 || fatw_flush(v) != 0 ||
	    rsec(v, lba, db) != 0) return -4;
	r = db + o;
	for (k = 0; k < 32; k++) r[k] = k < 11 ? s11[k] : 0;
	r[11] = 0x10;                                  /* directory attribute (dirs carry size 0) */
	wr16(r + 20, (uint16_t)(c >> 16));
	wr16(r + 26, (uint16_t)(c & 0xFFFF));
	return wsec(v, lba, db);
}

/* mkdir -p: create every missing component of an absolute path of 8.3 names.
 * Idempotent (existing components are descended into). 0 on success. */
static int fat_wr_mkpath_i(fat_vol *v, const char *path);

int fat_wr_mkpath(fat_vol *v, const char *path)
{
	char mb[256];
	int r;
	path = pico_profile_path(path, mb, sizeof mb);
	wr_lock(v);
	if (v->is_exfat) r = exfat_wr_mkpath(v, path);
	else {
		r = fat_wr_mkpath_i(v, path);
		if (fatw_flush(v) != 0 && r == 0) r = -9;
	}
	wr_unlock();
	return r;
}
static int fat_wr_mkpath_i(fat_vol *v, const char *path)
{
	char cur[256];
	const char *p = path;
	int curlen;
	if (!v->wr) return -1;
	cur[0] = '/'; cur[1] = 0; curlen = 1;
	while (*p == '/') p++;
	while (*p) {
		char child[256]; int ci = 0, n = 0;
		fat_dir d;
		int parent_is_root = (curlen == 1);
		int i;
		for (i = 0; i < curlen; i++) child[ci++] = cur[i];
		if (!parent_is_root) child[ci++] = '/';
		while (*p && *p != '/' && ci < 255) { child[ci++] = *p++; n++; }
		child[ci] = 0;
		while (*p == '/') p++;
		if (n == 0) break;
		if (fat_opendir(v, child, &d) != 0) {         /* missing -> create it */
			uint32_t pcl, prs, prl;
			int rc;
			if (dir_head(v, cur, &pcl, &prs, &prl) != 0) return -2;
			rc = mkdir_in(v, pcl, prs, prl, parent_is_root ? 0u : pcl, child + ci - n);
			if (rc != 0) return rc;
		}
		for (i = 0; i <= ci; i++) cur[i] = child[i];  /* descend: cur = child */
		curlen = ci;
	}
	return 0;
}
