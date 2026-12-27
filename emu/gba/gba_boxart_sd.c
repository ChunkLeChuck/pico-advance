/* SD-backed box art loader (see gba_boxart_sd.h). LK-only. */
#include "gba_boxart_sd.h"
#include "gba_boxart.h"
#include "fat_wr.h"

/* GammaOS's own box art folder of each console type (sd_fat.h GBA_CONSOLE_*) */
static const char *const s_art_dir[] = {
	"/roms/gb/boxart", "/roms/gbc/boxart", "/roms/gba/boxart", "/roms/snes/boxart",
	"/roms/genesis/boxart", "/roms/sms/boxart", "/roms/gg/boxart", "/roms/sg/boxart",
	"/roms/nes/boxart",
};

const char *gba_boxart_home_dir(int console)
{
	if (console < 0 || console >= (int)(sizeof s_art_dir / sizeof s_art_dir[0])) return 0;
	return s_art_dir[console];
}

void gba_boxart_dir(const gba_rom_entry *rom, char *out, int cap)
{
	const char *d = gba_sd_rom_dir(rom), *t = "/boxart";
	int k = 0;
	while (*d && k < cap - 1) out[k++] = *d++;
	while (*t && k < cap - 1) out[k++] = *t++;
	out[k] = 0;
}

static int same_ci(const char *a, const char *b)
{
	for (; *a && *b; a++, b++) {
		char x = *a, y = *b;
		if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
		if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
		if (x != y) return 0;
	}
	return *a == *b;
}

/* the file in dir that starts at cluster clus, or (name given) of that name, into e: 1 found, 0 not
 * there, -1 the card cannot be read */
static int file_find(fat_vol *v, const char *dir, const char *name, uint32_t clus, fat_dirent *e)
{
	static fat_dir d;
	int r = fat_opendir(v, dir, &d);
	if (r != 0) return r == FAT_EIO ? -1 : 0;
	while (fat_readdir(&d, e) == 1)
		if (!e->is_dir && (name ? fat_name_eq(name, e->name) : e->first_clus == clus)) return 1;
	return d.end == 2 ? -1 : 0;
}
int gba_sd_delete_game(fat_vol *v, const gba_rom_entry *rom)
{
	extern void card_writer_flush(void) __attribute__((weak));
	static fat_dirent e;
	const char *dir = gba_sd_rom_dir(rom), *home = gba_boxart_home_dir((int)rom->type);
	char art[112], nm[288];
	int k, r = -1;
	if (rom->first_clus < 2) return -1;
	if (card_writer_flush) card_writer_flush();
	/* The game first (a card that takes no write keeps both). Whether it is gone, its folder says: a
	 * name the delete does not match is left alone without an error, and an error may come after the
	 * game went. The delete's own word counts only when the folder cannot be read. */
	k = file_find(v, dir, 0, rom->first_clus, &e);
	if (k == 1) {
		r = fat_wr_delete(v, dir, e.name, e.first_clus);
		k = file_find(v, dir, 0, rom->first_clus, &e);
	}
	if (k == 1 || (k < 0 && r != 0)) return -1;
	/* its label, where gba_boxart_load_sd reads it (not the older cut names: they may be another
	 * game's) */
	gba_boxart_dir(rom, art, sizeof art);
	gba_sd_file_name(rom->name, "ART", nm, sizeof nm, 0);
	if (file_find(v, art, nm, 0, &e) == 1) fat_wr_delete(v, art, e.name, e.first_clus);
	if (home && !same_ci(art, home) && file_find(v, home, nm, 0, &e) == 1) fat_wr_delete(v, home, e.name, e.first_clus);
	return 0;
}

int gba_boxart_load_sd(fat_vol *v, const gba_rom_entry *rom,
		       unsigned char *scratch, unsigned scratch_cap,
		       unsigned char *dst, unsigned dst_cap, unsigned pixels_off,
		       snes_img_entry *out)
{
	char dir[112];
	const char *home;
	int n;
	unsigned short w = 0, h = 0;

	if (!v || !rom || !scratch || !dst || !out)
		return -1;
	home = gba_boxart_home_dir((int)rom->type);
	if (!home)
		return -1;

	/* The compact .ART for this ROM: <its folder>/boxart/<rombase>.ART, then GammaOS's own
	 * /roms/<system>/boxart (the art a release ships) for a game kept elsewhere.
	 * gba_sd_load_named strips the ROM's extension and appends "ART". */
	gba_boxart_dir(rom, dir, sizeof dir);
	n = gba_sd_load_named(v, dir, rom->name, "ART", scratch, scratch_cap);
	if (n >= 0 && n < 12 && !same_ci(dir, home))
		n = gba_sd_load_named(v, home, rom->name, "ART", scratch, scratch_cap);
	if (n < 12)			/* missing / empty / too small for a header */
		return n < 0 ? FAT_EIO : -2;

	if (gba_boxart_decode(scratch, (unsigned)n, dst, dst_cap, &w, &h) != 0)
		return -3;

	out->w = w;
	out->h = h;
	out->flags = SNES_IMG_RGB565;
	out->pad = (unsigned short)gba_boxart_shell(scratch, (unsigned)n);	/* the cart's shell */
	out->pixels = pixels_off;	/* caller: dst == pack_base + pixels_off */
	return 0;
}
