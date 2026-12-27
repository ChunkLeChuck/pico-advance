/* exFAT backend - see fat_exfat.h. */
#include "fat_exfat.h"

/* ---- small helpers (no libc in LK) ---- */
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p)
{ return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v)
{ p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void ex_memcpy(void *d, const void *s, unsigned n)
{ unsigned char *dp = d; const unsigned char *sp = s; while (n--) *dp++ = *sp++; }
static void ex_memset(void *d, int c, unsigned n) { unsigned char *dp = d; while (n--) *dp++ = (unsigned char)c; }

static int rsec(fat_vol *v, uint32_t lba, uint8_t *b) { return v->rd(v->ctx, lba, 1, b) == 1 ? 0 : -1; }
static int wsec(fat_vol *v, uint32_t lba, const uint8_t *b) { return v->wr && v->wr(v->ctx, lba, 1, b) == 1 ? 0 : -1; }
static uint32_t clus_lba(fat_vol *v, uint32_t n) { return v->ex_heap_lba + ((n - 2u) << v->ex_spc_shift); }
static uint32_t cbytes(fat_vol *v) { return v->ex_spc * 512u; }
static int clus_ok(fat_vol *v, uint32_t n) { return n >= 2u && n < v->total_clusters + 2u; }

/* entry types */
#define ET_BITMAP   0x81
#define ET_UPCASE   0x82
#define ET_LABEL    0x83
#define ET_FILE     0x85
#define ET_STREAM   0xC0
#define ET_NAME     0xC1
#define ATTR_DIR    0x10
#define ATTR_ARCH   0x20
#define SF_ALLOC    0x01   /* stream GeneralSecondaryFlags: AllocationPossible */
#define SF_NOFAT    0x02   /* stream GeneralSecondaryFlags: NoFatChain (contiguous) */

/* ---- FAT (one sector cached) ---- */
#define FAT_ERR 0xFFFFFFFFu     /* the FAT cannot be read (no cluster has this number) */
/* the cluster after n in its chain; 0 at the end */
static uint32_t fat_next(fat_vol *v, uint32_t n, uint8_t *fatb, uint32_t *fatb_sec)
{
	uint32_t sec = v->ex_fat_lba + (n >> 7), off = (n & 127u) * 4u, val;
	if (!clus_ok(v, n)) return 0;
	if (sec != *fatb_sec) { if (v->rd(v->ctx, sec, 1, fatb) != 1) return FAT_ERR; *fatb_sec = sec; }
	val = rd32(fatb + off);
	return (val >= 0xFFFFFFF8u || !clus_ok(v, val)) ? 0 : val;
}
/* the cluster that holds byte offset `pos` of a chain / run starting at `first` */
static uint32_t clus_at(fat_vol *v, uint32_t first, int nofat, uint32_t pos, uint8_t *fatb, uint32_t *fatb_sec)
{
	uint32_t skip = pos / cbytes(v), c = first, i;
	if (nofat) return clus_ok(v, first + skip) ? first + skip : 0;
	for (i = 0; i < skip && c; i++) c = fat_next(v, c, fatb, fatb_sec);
	return c == FAT_ERR ? 0 : c;
}

/* ---- mount ---- */
int exfat_mount(fat_vol *v, uint32_t part_lba, const uint8_t *b)
{
	uint32_t fat_off = rd32(b + 0x50), fat_len = rd32(b + 0x54), heap_off = rd32(b + 0x58);
	uint32_t ccount = rd32(b + 0x5C), root = rd32(b + 0x60);
	uint8_t bps_shift = b[0x6C], spc_shift = b[0x6D], nfats = b[0x6E];
	uint16_t flags = rd16(b + 0x6A);
	if (bps_shift != 9) return -1;                      /* 512 byte sectors only */
	if (spc_shift > 16 || nfats < 1 || nfats > 2) return -1;
	if (fat_off == 0 || fat_len == 0 || heap_off == 0 || ccount == 0) return -1;
	if (heap_off < fat_off + fat_len * nfats) return -1;
	if (root < 2u || root >= ccount + 2u) return -1;
	v->is_exfat = 1; v->is_fat32 = 0;
	v->part_lba = part_lba;
	v->ex_spc_shift = spc_shift; v->ex_spc = 1u << spc_shift;
	v->ex_fat_len = fat_len;
	v->ex_fat_lba = part_lba + fat_off + ((flags & 1u) && nfats == 2 ? fat_len : 0u);   /* ActiveFat */
	v->ex_heap_lba = part_lba + heap_off;
	v->total_clusters = ccount;
	v->root_cluster = root;
	v->sec_per_clus = (uint8_t)(v->ex_spc > 255u ? 255u : v->ex_spc);   /* informational only */
	v->num_fats = nfats;
	v->bytes_per_sec = 512;
	v->ex_bitmap_clus = 0; v->ex_bitmap_len = 0; v->ex_upcase_clus = 0; v->ex_upcase_len = 0;
	/* the root holds the bitmap and up-case entries; walk its first cluster(s) for them */
	{
		uint8_t fatb[512]; uint32_t fatb_sec = 0xFFFFFFFFu, c = root, hops = 0;
		while (clus_ok(v, c) && hops++ < 64u) {
			uint32_t s;
			for (s = 0; s < v->ex_spc; s++) {
				int i;
				uint8_t sb[512];
				if (rsec(v, clus_lba(v, c) + s, sb) != 0) return -2;
				for (i = 0; i < 16; i++) {
					const uint8_t *e = sb + i * 32;
					if (e[0] == 0) goto done;
					if (e[0] == ET_BITMAP && !(e[1] & 1u)) { v->ex_bitmap_clus = rd32(e + 0x14); v->ex_bitmap_len = rd32(e + 0x18); }
					else if (e[0] == ET_UPCASE) { v->ex_upcase_clus = rd32(e + 0x14); v->ex_upcase_len = rd32(e + 0x18); }
				}
			}
			c = fat_next(v, c, fatb, &fatb_sec);
		}
	}
done:
	if (!clus_ok(v, v->ex_bitmap_clus) || v->ex_bitmap_len < (ccount + 7u) / 8u) return -3;
	return 0;
}

/* ---- directory iteration ---- */
static void dir_set(fat_vol *v, fat_dir *d, uint32_t first, int nofat, uint32_t len)
{
	d->v = v; d->end = 0; d->hops = 0; d->ent_in_sec = 0; d->sec_in_clus = 0;
	d->cluster = first; d->ex_first = first; d->ex_nofat = (uint8_t)nofat; d->ex_len = len; d->ex_pos = 0;
	d->root_sec = 0; d->root_left = 0;
}
/* next raw 32 byte entry; 0 at end */
static int next_raw(fat_dir *d, uint8_t out[32])
{
	fat_vol *v = d->v;
	uint8_t fatb[512], sb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
	if (d->end) return 0;
	if (d->ex_len && d->ex_pos >= d->ex_len) { d->end = 1; return 0; }
	if (!clus_ok(v, d->cluster)) { d->end = 1; return 0; }
	if (rsec(v, clus_lba(v, d->cluster) + d->sec_in_clus, sb) != 0) { d->end = 1; return 0; }
	ex_memcpy(out, sb + d->ent_in_sec * 32, 32);
	d->ex_pos += 32;
	if (++d->ent_in_sec >= 16) {
		d->ent_in_sec = 0;
		if (++d->sec_in_clus >= v->ex_spc) {
			d->sec_in_clus = 0;
			if (d->ex_nofat) d->cluster++;
			else d->cluster = fat_next(v, d->cluster, fatb, &fatb_sec);
			if (!clus_ok(v, d->cluster) || ++d->hops > v->total_clusters) d->end = 1;
		}
	}
	if (out[0] == 0) { d->end = 1; return 0; }
	return 1;
}

int exfat_readdir(fat_dir *d, fat_dirent *e)
{
	uint8_t rec[32];
	while (next_raw(d, rec)) {
		int secs, got_stream = 0, nlen = 0, ni = 0, k, uo = 0, ufull = 0;
		uint8_t attr;
		uint32_t hi = 0;                                 /* a high surrogate waiting for its pair */
		uint16_t tail[16];                               /* the name's last units: its extension */
		if (rec[0] != ET_FILE) continue;                 /* deleted, bitmap, label, up-case, unknown */
		secs = rec[1]; attr = rec[4];
		e->name[0] = 0; e->size = 0; e->first_clus = 0; e->ex_nofat = 0; e->ex_dir_len = 0;
		e->is_dir = (attr & ATTR_DIR) ? 1 : 0;
		for (k = 0; k < secs; k++) {
			uint8_t s[32]; int j;
			if (!next_raw(d, s)) return 0;
			if (s[0] == ET_STREAM) {
				got_stream = 1;
				nlen = s[3];
				e->ex_nofat = (s[1] & SF_NOFAT) ? 1 : 0;
				e->first_clus = rd32(s + 0x14);
				e->size = rd32(s + 0x18);                /* low 32 bits: our files are far smaller */
				e->ex_dir_len = e->size;
				if (rd32(s + 0x1C)) e->size = 0xFFFFFFFFu;
			} else if (s[0] == ET_NAME) {
				/* UTF-8 made as the units come, up to the last character that fits whole */
				for (j = 0; j < 15 && ni < nlen && ni < 255; j++, ni++) {
					uint32_t u = rd16(s + 2 + j * 2), c;
					tail[ni & 15] = (uint16_t)u;
					if (u >= 0xD800 && u < 0xDC00) { c = hi ? 0xFFFDu : 0; hi = u; }
					else if (u >= 0xDC00 && u < 0xE000) { c = hi ? 0x10000u + ((hi - 0xD800u) << 10) + (u - 0xDC00u) : 0xFFFDu; hi = 0; }
					else {
						if (hi && !ufull) { int r = fat_u8_put(e->name, uo, 256, 0xFFFDu); if (r < 0) ufull = 1; else uo = r; }
						c = u; hi = 0;
					}
					if (c && !ufull) { int r = fat_u8_put(e->name, uo, 256, c); if (r < 0) ufull = 1; else uo = r; }
				}
			}
		}
		if (hi && !ufull) { int r = fat_u8_put(e->name, uo, 256, 0xFFFDu); if (r >= 0) uo = r; else ufull = 1; }
		e->name[uo] = 0;
		if (ufull) {	/* too long for the name: it keeps its extension */
			uint16_t t[16];
			int nt = ni < 16 ? ni : 16;
			for (k = 0; k < nt; k++) t[k] = tail[(ni - nt + k) & 15];
			uo = fat_name_keep_ext(e->name, uo, 256, t, nt);
		}
		if (!got_stream || ni == 0) continue;
		if (e->is_dir) e->size = 0;
		return 1;
	}
	return 0;
}

/* a directory a listing found (its entry), positioned at its start */
void exfat_dir_at(fat_vol *v, fat_dir *d, const fat_dirent *e)
{
	dir_set(v, d, e->first_clus, e->ex_nofat, e->ex_dir_len);
}

/* resolve a directory path; fills d (position at its start) */
int exfat_opendir(fat_vol *v, const char *path, fat_dir *d)
{
	fat_dir cur;
	const char *p = path;
	dir_set(v, &cur, v->root_cluster, 0, 0);
	while (*p == '/') p++;
	while (*p) {
		char comp[256]; int n = 0, found = 0;
		fat_dirent e;
		while (*p && *p != '/' && n < 255) comp[n++] = *p++;
		comp[n] = 0;
		while (*p == '/') p++;
		if (n == 0) break;
		while (exfat_readdir(&cur, &e)) {
			if (e.is_dir && fat_name_eq(comp, e.name)) { dir_set(v, &cur, e.first_clus, e.ex_nofat, e.ex_dir_len); found = 1; break; }
		}
		if (!found) return -2;
	}
	*d = cur;
	return 0;
}

static void split_path(const char *path, char *dir, const char **fname)
{
	const char *slash = 0, *p;
	int dn, i;
	for (p = path; *p; p++) if (*p == '/') slash = p;
	dn = slash ? (int)(slash - path) : 0;
	if (dn > 255) dn = 255;
	for (i = 0; i < dn; i++) dir[i] = path[i];
	dir[dn] = 0;
	if (dn == 0) { dir[0] = '/'; dir[1] = 0; }
	*fname = slash ? slash + 1 : path;
}

int exfat_open(fat_vol *v, const char *path, fat_file *f)
{
	char dir[256]; const char *fname;
	fat_dir d; fat_dirent e;
	split_path(path, dir, &fname);
	if (exfat_opendir(v, dir, &d) != 0) return -2;
	while (exfat_readdir(&d, &e)) {
		if (!e.is_dir && fat_name_eq(fname, e.name)) {
			f->v = v; f->first_clus = e.first_clus; f->size = e.size; f->ex_nofat = e.ex_nofat;
			return 0;
		}
	}
	return -3;
}

uint32_t exfat_read(fat_file *f, uint32_t off, void *buf, uint32_t len)
{
	fat_vol *v = f->v;
	uint32_t cb = cbytes(v), got = 0, clus, inclus;
	uint8_t *out = buf;
	uint8_t fatb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
	if (off >= f->size || !f->first_clus) return 0;
	if (off + len > f->size) len = f->size - off;
	clus = clus_at(v, f->first_clus, f->ex_nofat, off, fatb, &fatb_sec);
	inclus = off % cb;
	while (len && clus_ok(v, clus)) {
		if (inclus == 0 && len >= cb) {
			/* whole clusters: coalesce a contiguous run into one transfer */
			uint32_t want = len / cb, run = 1, c = clus, succ, nsec;
			if (f->ex_nofat) { run = want; succ = clus + want; }
			else {
				succ = fat_next(v, c, fatb, &fatb_sec);
				while (run < want && succ == c + 1u) { c = succ; run++; succ = fat_next(v, c, fatb, &fatb_sec); }
			}
			nsec = run << v->ex_spc_shift;
			if (v->rd(v->ctx, clus_lba(v, clus), nsec, out + got) != nsec) return got;
			got += nsec * 512u; len -= nsec * 512u;
			clus = succ;
			continue;
		}
		{
			uint32_t sec = inclus / 512u, so = inclus % 512u, lba = clus_lba(v, clus) + sec;
			while (sec < v->ex_spc && len) {
				if (so == 0 && len >= 512u) {
					uint32_t maxsec = v->ex_spc - sec, wantsec = len / 512u, nsec = wantsec < maxsec ? wantsec : maxsec;
					if (v->rd(v->ctx, lba, nsec, out + got) != nsec) return got;
					got += nsec * 512u; len -= nsec * 512u; sec += nsec; lba += nsec;
				} else {
					uint32_t n = 512u - so; uint8_t sb[512];
					if (n > len) n = len;
					if (rsec(v, lba, sb) != 0) return got;
					ex_memcpy(out + got, sb + so, n);
					got += n; len -= n; so = 0; sec++; lba++;
				}
			}
			inclus = 0;
			if (len) clus = f->ex_nofat ? clus + 1u : fat_next(v, clus, fatb, &fatb_sec);
		}
	}
	return got;
}

/* ======================= write side =======================
 * A read or write that fails ends the operation with an error. Space whose entry may be on the card,
 * or still there, stays taken then: the next file must never get it. */

/* allocation bitmap: one cached sector, write-back */
typedef struct { fat_vol *v; uint8_t buf[512]; uint32_t sec; int valid, dirty; } bm_t;
static uint32_t bm_sector_lba(fat_vol *v, uint32_t byteoff)
{
	/* the bitmap is a plain file in the cluster heap; it is small (ClusterCount/8 bytes) and
	 * mkfs places it contiguously, but follow the chain to be safe */
	uint8_t fatb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
	uint32_t c = clus_at(v, v->ex_bitmap_clus, 0, byteoff, fatb, &fatb_sec);
	if (!c) return 0;
	return clus_lba(v, c) + (byteoff % cbytes(v)) / 512u;
}
static int bm_flush(bm_t *b) { if (b->valid && b->dirty) { if (wsec(b->v, b->sec, b->buf) != 0) return -1; b->dirty = 0; } return 0; }
static int bm_load(bm_t *b, uint32_t byteoff)
{
	uint32_t lba = bm_sector_lba(b->v, byteoff & ~511u);
	if (!lba) return -1;
	if (b->valid && b->sec == lba) return 0;
	if (bm_flush(b) != 0) return -1;
	if (rsec(b->v, lba, b->buf) != 0) { b->valid = 0; return -1; }
	b->sec = lba; b->valid = 1;
	return 0;
}
static int bm_get(bm_t *b, uint32_t clus)   /* 1 = allocated, -1 = error */
{
	uint32_t bit = clus - 2u;
	if (bm_load(b, bit / 8u) != 0) return -1;
	return (b->buf[(bit / 8u) & 511u] >> (bit & 7u)) & 1u;
}
static int bm_set(bm_t *b, uint32_t clus, int on)
{
	uint32_t bit = clus - 2u;
	if (bm_load(b, bit / 8u) != 0) return -1;
	if (on) b->buf[(bit / 8u) & 511u] |= (uint8_t)(1u << (bit & 7u));
	else    b->buf[(bit / 8u) & 511u] &= (uint8_t)~(1u << (bit & 7u));
	b->dirty = 1;
	return 0;
}
/* find `n` free clusters in a row; 0 if none */
static uint32_t bm_find_run(bm_t *b, uint32_t n)
{
	fat_vol *v = b->v;
	uint32_t c, run = 0, start = 0;
	for (c = 2u; c < v->total_clusters + 2u; c++) {
		int a = bm_get(b, c);
		if (a < 0) return 0;
		if (!a) { if (run == 0) start = c; if (++run >= n) return start; }
		else run = 0;
	}
	return 0;
}

/* FAT writes for chained files (rare: only when no contiguous run is free) */
static int fat_set(fat_vol *v, uint32_t n, uint32_t val)
{
	uint8_t b[512]; uint32_t sec = v->ex_fat_lba + (n >> 7), off = (n & 127u) * 4u;
	if (!clus_ok(v, n) || rsec(v, sec, b) != 0) return -1;   /* (a damaged entry's: its place is not in the FAT) */
	wr32(b + off, val);
	return wsec(v, sec, b);
}

/* ---- entry set helpers ---- */
static uint16_t set_checksum(const uint8_t *ents, int nents)
{
	uint16_t s = 0; int i;
	for (i = 0; i < nents * 32; i++) {
		if (i == 2 || i == 3) continue;
		s = (uint16_t)(((s & 1u) ? 0x8000u : 0u) + (s >> 1) + ents[i]);
	}
	return s;
}
/* up-case one UTF-16 unit through the volume's table (compressed form: a 0xFFFF marker
 * followed by a count means "identity for the next count code points"). ASCII only needs
 * the plain rule, but the hash must match what Windows computes, so read the table. */
static uint16_t upcase_unit(fat_vol *v, uint16_t ch)
{
	uint32_t pos = 0, code = 0, fpos;
	uint8_t fatb[512], sb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
	if (!v->ex_upcase_clus) return (ch >= 'a' && ch <= 'z') ? (uint16_t)(ch - 32) : ch;
	for (fpos = 0; fpos + 2u <= v->ex_upcase_len; ) {
		uint32_t c = clus_at(v, v->ex_upcase_clus, 0, fpos, fatb, &fatb_sec);
		uint32_t lba, so; uint16_t u;
		if (!c) break;
		lba = clus_lba(v, c) + (fpos % cbytes(v)) / 512u; so = fpos % 512u;
		if (rsec(v, lba, sb) != 0) break;
		u = rd16(sb + so);
		fpos += 2;
		if (u == 0xFFFF) {                                /* run of identity mappings */
			uint32_t cnt;
			c = clus_at(v, v->ex_upcase_clus, 0, fpos, fatb, &fatb_sec);
			if (!c) break;
			lba = clus_lba(v, c) + (fpos % cbytes(v)) / 512u; so = fpos % 512u;
			if (rsec(v, lba, sb) != 0) break;
			cnt = rd16(sb + so);
			fpos += 2;
			if (ch >= code && ch < code + cnt) return ch;
			code += cnt;
			continue;
		}
		if (code == ch) return u;
		code++;
		pos++;
		if (code > ch) break;
	}
	return (ch >= 'a' && ch <= 'z') ? (uint16_t)(ch - 32) : ch;
}
static uint16_t name_hash(fat_vol *v, const char *name, int nlen)
{
	uint16_t h = 0; int i;
	for (i = 0; i < nlen; i++) {
		uint16_t u = upcase_unit(v, fat_u8_unit_at(name, i));
		h = (uint16_t)(((h & 1u) ? 0x8000u : 0u) + (h >> 1) + (u & 0xffu));
		h = (uint16_t)(((h & 1u) ? 0x8000u : 0u) + (h >> 1) + (u >> 8));
	}
	return h;
}
/* a fixed, valid exFAT timestamp: 2026-01-01 00:00:00 (year since 1980 in bits 25..31) */
static uint32_t fixed_time(void) { return ((2026u - 1980u) << 25) | (1u << 21) | (1u << 16); }

/* ---- directory slot iterator over physical entries (position aware) ---- */
typedef struct { fat_dir d; uint32_t lba; int ent; } dit_t;
static void dit_init(dit_t *it, fat_vol *v, const fat_dir *dir) { it->d = *dir; dir_set(v, &it->d, dir->ex_first, dir->ex_nofat, dir->ex_len); }
/* next physical entry: 1 with rec/lba/ent, 0 when the directory's allocation ends (past the
 * 0x00 terminator too, so free slots after the end are visible), -1 if the card cannot be read */
static int dit_next(dit_t *it, uint8_t rec[32])
{
	fat_dir *d = &it->d; fat_vol *v = d->v;
	uint8_t fatb[512], sb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
	if (d->cluster == FAT_ERR) return -1;
	if (d->end) return 0;
	if (d->ex_len && d->ex_pos >= d->ex_len) { d->end = 1; return 0; }
	if (!clus_ok(v, d->cluster)) { d->end = 1; return 0; }
	it->lba = clus_lba(v, d->cluster) + d->sec_in_clus; it->ent = (int)d->ent_in_sec;
	if (rsec(v, it->lba, sb) != 0) { d->cluster = FAT_ERR; return -1; }
	ex_memcpy(rec, sb + d->ent_in_sec * 32, 32);
	d->ex_pos += 32;
	if (++d->ent_in_sec >= 16) {
		d->ent_in_sec = 0;
		if (++d->sec_in_clus >= v->ex_spc) {
			d->sec_in_clus = 0;
			if (d->ex_nofat) d->cluster++;
			else d->cluster = fat_next(v, d->cluster, fatb, &fatb_sec);
			if (!clus_ok(v, d->cluster) || ++d->hops > v->total_clusters) d->end = 1;
		}
	}
	return 1;
}

/* free the clusters of a file: bitmap bits (+ nothing in the FAT for a contiguous run; the
 * chain entries of a chained file are left, exFAT ignores FAT contents of free clusters) */
static void free_clusters(fat_vol *v, bm_t *bm, uint32_t first, int nofat, uint32_t len)
{
	uint32_t n = len ? (len + cbytes(v) - 1u) / cbytes(v) : 0u, i, c = first;
	uint8_t fatb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
	for (i = 0; i < n && clus_ok(v, c); i++) {
		uint32_t nx = nofat ? c + 1u : fat_next(v, c, fatb, &fatb_sec);
		if (bm_set(bm, c, 0) != 0) return;
		c = nx;
	}
}

/* resolve dirpath to a fat_dir plus, for a subdirectory, the location of its stream entry in
 * the parent (needed to grow the directory); the root has none (lba 0). -1: not there, -2: the
 * card cannot be read */
static int dir_resolve(fat_vol *v, const char *dirpath, fat_dir *out, uint32_t *str_lba, int *str_ent)
{
	fat_dir cur; const char *p = dirpath; int r = 0;
	*str_lba = 0; *str_ent = 0;
	dir_set(v, &cur, v->root_cluster, 0, 0);
	while (*p == '/') p++;
	while (*p) {
		char comp[256]; int n = 0, found = 0;
		while (*p && *p != '/' && n < 255) comp[n++] = *p++;
		comp[n] = 0;
		while (*p == '/') p++;
		if (n == 0) break;
		{
			dit_t it; uint8_t rec[32];
			dit_init(&it, v, &cur);
			while ((r = dit_next(&it, rec)) > 0) {
				int secs, k, nlen = 0, ni = 0; uint16_t nm[255]; uint8_t attr;
				uint32_t first = 0, dlen = 0, slba = 0; int sent = 0, nofat = 0;
				if (rec[0] == 0) break;
				if (rec[0] != ET_FILE) continue;
				secs = rec[1]; attr = rec[4];
				for (k = 0; k < secs; k++) {
					uint8_t s[32]; int j;
					if ((r = dit_next(&it, s)) <= 0) break;
					if (s[0] == ET_STREAM) { nlen = s[3]; nofat = (s[1] & SF_NOFAT) ? 1 : 0; first = rd32(s + 0x14); dlen = rd32(s + 0x18); slba = it.lba; sent = it.ent; }
					else if (s[0] == ET_NAME) for (j = 0; j < 15 && ni < nlen && ni < 255; j++, ni++) nm[ni] = rd16(s + 2 + j * 2);
				}
				if (r < 0) break;
				if ((attr & ATTR_DIR) && fat_u16_is(comp, nm, ni)) {
					dir_set(v, &cur, first, nofat, dlen); *str_lba = slba; *str_ent = sent; found = 1; break;
				}
			}
		}
		if (!found) return r < 0 ? -2 : -1;
	}
	*out = cur;
	return 0;
}

/* rewrite a directory's stream entry in its parent (start, lengths, NoFatChain flag), and in the
 * file entry in front of it the set's checksum. (The set is read as if its sectors were consecutive:
 * in a parent of many entries it may go on in another cluster, which its types tell: -1 then) */
static int update_stream(fat_vol *v, uint32_t str_lba, int str_ent, const fat_dir *dir)
{
	uint8_t b[512], set[19 * 32], *e = set + 32;
	uint32_t lba = str_ent ? str_lba : str_lba - 1u;
	int ent = (str_ent + 15) & 15, n = 3, k;
	for (k = 0; k < n; k++) {
		if (rsec(v, lba + (uint32_t)(ent + k) / 16u, b) != 0) return -1;
		ex_memcpy(set + k * 32, b + (ent + k) % 16 * 32, 32);
		if (k ? (set[k * 32] & 0xC0) != 0xC0 : set[0] != ET_FILE || set[1] < 2 || set[1] > 18) return -1;
		n = set[1] + 1;
	}
	e[1] = (uint8_t)((e[1] & ~SF_NOFAT) | (dir->ex_nofat ? SF_NOFAT : 0));
	wr32(e + 0x08, dir->ex_len); wr32(e + 0x0C, 0); wr32(e + 0x18, dir->ex_len); wr32(e + 0x1C, 0);
	wr32(e + 0x14, dir->ex_first);
	wr16(set + 2, set_checksum(set, n));
	if (ent == 15) {                                     /* two sectors, else both in one write */
		if (rsec(v, lba + 1u, b) != 0) return -1;
		ex_memcpy(b, e, 32);
		if (wsec(v, lba + 1u, b) != 0) return -1;
	}
	if (rsec(v, lba, b) != 0) return -1;
	ex_memcpy(b + ent * 32, set, ent == 15 ? 32 : 64);
	return wsec(v, lba, b);
}

/* grow a directory by one cluster. A contiguous directory extends in place when the next
 * cluster is free; otherwise it is converted to a FAT chain (its clusters linked in the FAT,
 * NoFatChain cleared in the parent) and the new cluster linked on. The root is always chained
 * and has no length to maintain. The directory gets the cluster once it is empty and marked as
 * used on the card (a power cut before that leaves the directory as it was). */
static int dir_grow(fat_vol *v, bm_t *bm, fat_dir *dir, uint32_t str_lba, int str_ent)
{
	uint32_t cb = cbytes(v), nclus = dir->ex_len ? (dir->ex_len + cb - 1u) / cb : 0u, nc, s, link = 0;
	uint8_t zb[512];
	ex_memset(zb, 0, 512);
	if (dir->ex_nofat && dir->ex_len) {
		nc = dir->ex_first + nclus;
		if (clus_ok(v, nc) && bm_get(bm, nc) == 0) {
			if (bm_set(bm, nc, 1) != 0) return -1;
		} else {
			uint32_t i;
			nc = bm_find_run(bm, 1u);
			if (!nc) return -1;
			for (i = 0; i + 1u < nclus; i++) if (fat_set(v, dir->ex_first + i, dir->ex_first + i + 1u) != 0) return -1;
			if (fat_set(v, dir->ex_first + nclus - 1u, nc) != 0 || fat_set(v, nc, 0xFFFFFFFFu) != 0) return -1;
			if (bm_set(bm, nc, 1) != 0) return -1;
			dir->ex_nofat = 0;
		}
	} else {
		uint8_t fatb[512]; uint32_t fatb_sec = 0xFFFFFFFFu, last = dir->ex_first, nx, hops = 0;
		while (clus_ok(v, nx = fat_next(v, last, fatb, &fatb_sec)) && hops++ < v->total_clusters) last = nx;
		if (nx == FAT_ERR) return -1;
		nc = bm_find_run(bm, 1u);
		if (!nc) return -1;
		if (bm_set(bm, nc, 1) != 0 || fat_set(v, nc, 0xFFFFFFFFu) != 0) return -1;
		if (!last) { dir->ex_first = nc; dir->ex_nofat = 0; }   /* (a directory may have no cluster) */
		link = last;
	}
	for (s = 0; s < v->ex_spc; s++) if (wsec(v, clus_lba(v, nc) + s, zb) != 0) return -1;
	if (bm_flush(bm) != 0 || (link && fat_set(v, link, nc) != 0)) return -1;
	if (!str_lba) return 0;
	dir->ex_len += cb;
	return update_stream(v, str_lba, str_ent, dir);
}

/* the place (lba, ent of the first) of `need` consecutive free entries (deleted or past the end), the
 * directory made longer if it has none; -1: no place, or the card failed */
static int find_slots(fat_vol *v, bm_t *bm, fat_dir *dir, uint32_t str_lba, int str_ent, int need, uint32_t *lba, int *ent)
{
	int tries;
	for (tries = 0; tries < 4; tries++) {
		dit_t it; uint8_t rec[32]; int run = 0, r;
		dit_init(&it, v, dir);
		while ((r = dit_next(&it, rec)) > 0) {
			if (rec[0] & 0x80) { run = 0; continue; }
			if (run == 0) { *lba = it.lba; *ent = it.ent; }
			if (++run >= need) return 0;
		}
		if (r < 0 || dir_grow(v, bm, dir, str_lba, str_ent) != 0) return -1;
	}
	return -1;
}
/* write a set of `n` entries (19 at most) starting at (lba, ent), crossing sectors (the directory's
 * sectors are consecutive inside a cluster; the slot search guarantees the run stays inside the
 * directory's allocation). Each sector in one write, the one with the set's first entry last: a
 * power cut in between leaves entries without a file, which every reader skips. (A file entry alone
 * would take the entries of the next file written behind it for its own, and hide that file.) So
 * the sectors before the last are written as deleted entries first: they may be the end of the
 * directory, and nothing behind the end is read. */
static int write_entries(fat_vol *v, fat_dir *dir, uint32_t lba, int ent, const uint8_t *ents, int n)
{
	uint8_t b[512]; uint32_t fatb_sec = 0xFFFFFFFFu, at[3];
	int s = 0, i, k;
	at[0] = lba;
	/* the next sector only when there are entries for it: a set may end on the directory's last */
	for (i = 16 - ent; i < n; i += 16) {
		uint32_t rel = lba - v->ex_heap_lba, c = (rel >> v->ex_spc_shift) + 2u;
		if ((rel & (v->ex_spc - 1u)) + 1u < v->ex_spc) lba++;
		else {                                       /* the next cluster of the directory */
			c = dir->ex_nofat ? c + 1u : fat_next(v, c, b, &fatb_sec);
			if (!clus_ok(v, c)) return -1;
			lba = clus_lba(v, c);
		}
		at[++s] = lba;
	}
	for (k = -s; k <= s; k++) {                          /* sectors 0 to s - 1 deleted, then s to 0 in use */
		int q = k < 0 ? s + k : s - k;
		if (rsec(v, at[q], b) != 0) return -1;
		for (i = q ? q * 16 - ent : 0; i < n && i < (q + 1) * 16 - ent; i++) {
			uint8_t *e = b + (ent + i - q * 16) * 32;
			ex_memcpy(e, ents + i * 32, 32);
			if (k < 0) e[0] &= 0x7F;
		}
		if (wsec(v, at[q], b) != 0) return -1;
	}
	return 0;
}

/* build the file + stream + name entries for a UTF-8 name of nlen UTF-16 units */
static int build_set(fat_vol *v, uint8_t *set, const char *name, int nlen, uint16_t attr,
		     uint32_t first, uint32_t len, int nofat)
{
	int nents = (nlen + 14) / 15, k, i;
	uint32_t t = fixed_time();
	if (nlen < 1 || nlen > 255) return -1;
	ex_memset(set, 0, (2 + nents) * 32);
	set[0] = ET_FILE; set[1] = (uint8_t)(1 + nents);
	wr16(set + 4, attr);
	wr32(set + 8, t); wr32(set + 12, t); wr32(set + 16, t);
	set[32 + 0] = ET_STREAM;
	set[32 + 1] = (uint8_t)(SF_ALLOC | (nofat && first ? SF_NOFAT : 0));
	set[32 + 3] = (uint8_t)nlen;
	wr16(set + 32 + 4, name_hash(v, name, nlen));
	wr32(set + 32 + 8, len); wr32(set + 32 + 12, 0);
	wr32(set + 32 + 0x14, first);
	wr32(set + 32 + 0x18, len); wr32(set + 32 + 0x1C, 0);
	for (k = 0; k < nents; k++) {
		uint8_t *e = set + (2 + k) * 32;
		e[0] = ET_NAME;
		for (i = 0; i < 15; i++) {
			int ci = k * 15 + i;
			wr16(e + 2 + i * 2, ci < nlen ? fat_u8_unit_at(name, ci) : 0u);
		}
	}
	wr16(set + 2, set_checksum(set, 2 + nents));
	return 2 + nents;
}

/* delete the entry sets in `dir` named `name`: every file whose first cluster is not `clus`
 * (only = 0, a replace), or the file or (empty) folder that starts at `clus` (only = 1). -1: the
 * card failed, one of them may be left */
static int delete_match(fat_vol *v, bm_t *bm, fat_dir *dir, const char *name, uint32_t clus, int only)
{
	dit_t it; uint8_t rec[32]; int r;
	dit_init(&it, v, dir);
	while ((r = dit_next(&it, rec)) > 0) {
		uint32_t locs_lba[20]; int locs_ent[20], nl = 0;
		int secs, k, nlen = 0, ni = 0, nofat = 0; uint16_t nm[255]; uint32_t first = 0, dlen = 0;
		if (rec[0] == 0) break;
		if (rec[0] != ET_FILE) continue;
		locs_lba[nl] = it.lba; locs_ent[nl++] = it.ent;
		secs = rec[1];
		for (k = 0; k < secs; k++) {
			uint8_t s[32]; int j;
			if ((r = dit_next(&it, s)) <= 0) return r;
			if (nl < 20) { locs_lba[nl] = it.lba; locs_ent[nl++] = it.ent; }
			if (s[0] == ET_STREAM) { nlen = s[3]; nofat = (s[1] & SF_NOFAT) ? 1 : 0; first = rd32(s + 0x14); dlen = rd32(s + 0x18); }
			else if (s[0] == ET_NAME) for (j = 0; j < 15 && ni < nlen && ni < 255; j++, ni++) nm[ni] = rd16(s + 2 + j * 2);
		}
		if (ni && fat_u16_is(name, nm, ni) && (only ? first == clus : first != clus) && (only || !(rec[4] & ATTR_DIR))) {
			/* the in-use bits cleared a sector at a time, the one with the file entry first: a
			 * power cut after it leaves entries without a file, which every reader skips */
			for (k = 0; k < nl; ) {
				uint8_t b[512]; uint32_t lba = locs_lba[k];
				if (rsec(v, lba, b) != 0) return -1;
				for (; k < nl && locs_lba[k] == lba; k++) b[locs_ent[k] * 32] &= 0x7F;
				if (wsec(v, lba, b) != 0) return -1;
			}
			if (first) free_clusters(v, bm, first, nofat, dlen);
		}
	}
	return r < 0 ? -1 : 0;
}

/* delete the file `name` in `dirpath` that starts at cluster `first_clus`, and only that one */
int exfat_wr_delete(fat_vol *v, const char *dirpath, const char *name, uint32_t first_clus)
{
	fat_dir dir; uint32_t str_lba; int str_ent, r;
	bm_t bm;
	if (!v->wr) return -1;
	if (dir_resolve(v, dirpath, &dir, &str_lba, &str_ent) != 0) return -3;
	bm.v = v; bm.valid = 0; bm.dirty = 0;
	r = delete_match(v, &bm, &dir, name, first_clus, 1);
	return bm_flush(&bm) != 0 || r != 0 ? -9 : 0;
}

int exfat_wr_put(fat_vol *v, const char *dirpath, const char *name, const void *data, uint32_t len)
{
	fat_dir dir; uint32_t str_lba; int str_ent;
	bm_t bm; uint32_t cb, need, first = 0; int nofat = 1, nlen, nents, rc = 0;
	uint8_t set[19 * 32];
	const uint8_t *src = data;
	if (!v->wr) return -1;
	nlen = fat_u8_units(name);                        /* its length in UTF-16, as the card keeps it */
	if (nlen < 1 || nlen > 255) return -2;
	if (dir_resolve(v, dirpath, &dir, &str_lba, &str_ent) != 0) return -3;
	bm.v = v; bm.valid = 0; bm.dirty = 0;
	cb = cbytes(v);
	need = len ? (len + cb - 1u) / cb : 0u;
	/* allocate: a contiguous run first (no FAT chain), else a chain (also when a read of the bitmap
	 * failed: the clusters in front of a sector that cannot be read may do) */
	if (need) {
		first = bm_find_run(&bm, need);
		if (first) {
			uint32_t i;
			for (i = 0; i < need; i++) if (bm_set(&bm, first + i, 1) != 0) return -4;
		} else {
			uint32_t prev = 0, i, c = 2u, got = 0;
			nofat = 0;
			for (i = 0; i < need; i++) {
				int a = 1;                   /* (still 1: the card is full; -1: it cannot be read) */
				while (c < v->total_clusters + 2u && (a = bm_get(&bm, c)) > 0) c++;
				if (a != 0) { if (first) free_clusters(v, &bm, first, 0, got * cb); bm_flush(&bm); return -4; }
				if (bm_set(&bm, c, 1) != 0 || fat_set(v, c, 0xFFFFFFFFu) != 0) return -4;
				if (prev && fat_set(v, prev, c) != 0) return -4;
				if (!first) first = c;
				prev = c; got++; c++;
			}
		}
	}
	/* data */
	{
		uint32_t off = 0, c = first;
		uint8_t fatb[512]; uint32_t fatb_sec = 0xFFFFFFFFu;
		while (off < len && clus_ok(v, c)) {
			uint32_t remain = len - off, lba = clus_lba(v, c);
			if (remain >= cb) {
				uint32_t run = 1, cc = c, succ;
				if (nofat) { run = remain / cb; succ = c + run; }
				else { succ = fat_next(v, cc, fatb, &fatb_sec); while (run < remain / cb && succ == cc + 1u) { cc = succ; run++; succ = fat_next(v, cc, fatb, &fatb_sec); } }
				if (v->wr(v->ctx, lba, run << v->ex_spc_shift, src + off) != (run << v->ex_spc_shift)) { rc = -5; goto fail; }
				off += (run << v->ex_spc_shift) * 512u; c = succ;
			} else {
				uint32_t s = 0;
				while (s < v->ex_spc && off < len) {
					uint32_t rem2 = len - off;
					if (rem2 >= 512u) {
						uint32_t maxsec = v->ex_spc - s, nsec = rem2 / 512u; if (nsec > maxsec) nsec = maxsec;
						if (v->wr(v->ctx, lba + s, nsec, src + off) != nsec) { rc = -5; goto fail; }
						off += nsec * 512u; s += nsec;
					} else {
						uint8_t sec[512]; ex_memset(sec, 0, 512); ex_memcpy(sec, src + off, rem2);
						if (wsec(v, lba + s, sec) != 0) { rc = -5; goto fail; }
						off += rem2; s++;
					}
				}
				c = nofat ? c + 1u : fat_next(v, c, fatb, &fatb_sec);
			}
		}
		if (off < len) { rc = -5; goto fail; }       /* the FAT could not be read */
	}
	/* the entry set */
	nents = build_set(v, set, name, nlen, ATTR_ARCH, first, len, nofat);
	if (nents < 0) { rc = -6; goto fail; }
	{
		uint32_t slba; int sent;
		if (find_slots(v, &bm, &dir, str_lba, str_ent, nents, &slba, &sent) != 0) { rc = -7; goto fail; }
		/* its clusters are marked as used on the card before an entry has them: a power cut in
		 * between would give them to the next file too */
		if (bm_flush(&bm) != 0) { rc = -8; goto fail; }
		/* from here on an error leaves them taken: a write that reports one may be on the card */
		if (write_entries(v, &dir, slba, sent, set, nents) != 0) return -8;
	}
	/* the old file, if any, goes last: a power cut before this point leaves it intact */
	rc = delete_match(v, &bm, &dir, name, first ? first : 0xFFFFFFFFu, 0);
	return bm_flush(&bm) != 0 || rc != 0 ? -9 : 0;
fail:
	if (first) free_clusters(v, &bm, first, nofat, len ? len : 1u);
	bm_flush(&bm);
	return rc;
}

/* mkdir -p (names in UTF-8) */
int exfat_wr_mkpath(fat_vol *v, const char *path)
{
	char cur[256]; const char *p = path; int curlen = 1;
	if (!v->wr) return -1;
	cur[0] = '/'; cur[1] = 0;
	while (*p == '/') p++;
	while (*p) {
		char child[256]; int ci = 0, n = 0, i;
		fat_dir d; uint32_t str_lba; int str_ent;
		for (i = 0; i < curlen; i++) child[ci++] = cur[i];
		if (curlen > 1) child[ci++] = '/';
		while (*p && *p != '/' && ci < 255) { child[ci++] = *p++; n++; }
		child[ci] = 0;
		while (*p == '/') p++;
		if (n == 0) break;
		if ((i = dir_resolve(v, child, &d, &str_lba, &str_ent)) != 0) {
			const char *comp = child + ci - n;
			bm_t bm; uint32_t c, s, cb = cbytes(v); uint8_t zb[512], set[19 * 32]; int nents;
			uint32_t slba; int sent;
			int ulen = fat_u8_units(comp);
			if (ulen < 1 || ulen > 255) return -4;
			/* (made only if it is not there: with a read that failed, it may be) */
			if (i != -1 || dir_resolve(v, cur, &d, &str_lba, &str_ent) != 0) return -2;
			bm.v = v; bm.valid = 0; bm.dirty = 0;
			c = bm_find_run(&bm, 1u);
			if (!c || bm_set(&bm, c, 1) != 0) { bm_flush(&bm); return -3; }
			ex_memset(zb, 0, 512);
			for (s = 0; s < v->ex_spc; s++) if (wsec(v, clus_lba(v, c) + s, zb) != 0) { bm_flush(&bm); return -3; }
			nents = build_set(v, set, comp, ulen, ATTR_DIR, c, cb, 1);
			if (nents < 0) { bm_flush(&bm); return -4; }
			if (find_slots(v, &bm, &d, str_lba, str_ent, nents, &slba, &sent) != 0) { bm_set(&bm, c, 0); bm_flush(&bm); return -5; }
			if (bm_flush(&bm) != 0 || write_entries(v, &d, slba, sent, set, nents) != 0) return -6;
		}
		for (i = 0; i <= ci; i++) cur[i] = child[i];
		curlen = ci;
	}
	return 0;
}
