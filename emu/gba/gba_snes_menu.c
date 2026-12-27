/*
 * GBA-from-SD ROM selector rendered with the REAL SNES-Classic-mini menu engine
 * (emu/gba/menu/snes_menu.c, imported 1:1 from the lk-snes-menu branch). The
 * authentic SNES home menu (menubar, wallpaper, fonts, sounds, carousel, HUD,
 * SUPER NINTENDO bar) drives the flow; only the per-card boxart is swapped for a
 * GBA cartridge placeholder and the roster is the microSD ROM list. A/Start
 * launches the focused ROM.
 *
 * gba_snes_menu_run() mirrors the old gba_menu_run() contract: returns the picked
 * ROM index, or -2 if the SNES asset pack is not present in boot_b (the caller
 * falls back to the plain list -> never-brick).
 *
 * Runs at 2000 MHz for 60fps (reuses the SNES perf: cached wallpaper + static
 * chrome + card-tile cache). During ROM-select the 64MB GBA emulator arena and
 * the free window above it are all unused, so the whole [0x50000000,0x56000000)
 * WB region backs the pack blob + node pools + render caches.
 */
#include "menu/snes_pack.h"
#include <platform/ayaneo_volume_input.h>
#include "menu/snes_render.h"
#include "menu/snes_menu.h"
#include "menu/snes_audio.h"
#include "sd_fat.h"                 /* gba_rom_entry */
#include "pico_fold.h"              /* names in the themes' ASCII fonts */
#include "pico_names.h"             /* names in any script: the card's names pack */
#include "gba_sd_save.h"            /* the games' files under their older names */
#include "gba_boxart.h"             /* gba_boxart_decode */
#include "pico_libmem.h"            /* the roster's tables, PICO_GAMES_MAX */
#include "gba_boxart_sd.h"          /* gba_boxart_load_sd */
#include "pico_artimport.h"         /* pico_artimport_run */
#include "rom_archive.h"            /* why a game did not start */
#include "pico_i18n.h"              /* the menus' languages */
#define PICO_LINK 1                 /* the consoles with Bluetooth: X opens Link (pico_link_ui.h) */
#include "pico_link_ui.h"
#include "pico_classic_igm.h"       /* the in-game menu in this theme's look */
#include "pico_classic_set.h"       /* the menubar's pages: Link, Display, Settings, Language, System */
#include "pico_classic_ui.h"        /* the language's letters for the menu's fonts */
#include "pico_input.h"             /* Pico Advance: LC and RC, the brightness on the shelf */
#include <arch/arm/mmu.h>           /* arch_mmu_map: the box art slots (SNES_BOXART_PA) */
#include <kernel/thread.h>          /* thread_sleep */
#include <kernel/mutex.h>           /* the box art loader is shared with the listing thread */
#include <string.h>                 /* memcpy for the launch snapshot */
#include <stdint.h>                 /* uintptr_t, size_t */

extern fat_vol *gba_sd_menu_vol(void);   /* the mounted SD volume (gba_driver.c) */

/* Punch-hole launch transition (see ayaneo_gba_punch_frame in mt_disp_drv.c): the
 * menu captures its final frame here on launch, then the driver composites live
 * gameplay inside a growing circle over it. The snapshot lives just above the 64MB
 * gpSP arena [0x50000000,0x54000000) - free during the game, in the mapped WB
 * scratch window - so it survives the ROM load into the transition. */
#define GBA_PUNCH_SNAP_PA  0x54000000u
int gba_punch_ready = 0;            /* set on launch; consumed by the driver loop */
extern int ayaneo_punch_steps(void);   /* the transition's frames (mt_disp_drv.c) */

/* Reverse punch-hole transition (in-game "Close" -> back to the SNES selector): the
 * driver freezes the last game frame here and arms it; on re-entry the menu renders
 * one frame, then shrinks the frozen game into a hole that reveals the menu. Both
 * buffers sit in the free scratch above the menu caches. These three transition
 * buffers are FIXED; the boxart + card-tile caches are packed into the disjoint gaps
 * around them (see the SNES_CTILE2_PA/SNES_BOXART_PA/SNES_FCT_PA layout below). */
#include "menu/gba_punch.h"         /* gba_punch_composite */
extern unsigned int gpt4_get_current_tick(void);
extern void arch_clean_cache_range(unsigned long start, unsigned int len);
#define GBA_REVERSE_SNAP_PA 0x55000000u   /* rendered menu frame (fb-size) = reveal */
#define GBA_GAME_FREEZE_PA  0x55800000u   /* frozen 240x160 RGB565 game frame */
#define GBA_GAME_FULL_PA    0x55900000u   /* game pre-rendered full-screen BGRA (fast reverse) */
#define GBA_REVERSE_MS      180u
static int g_reverse_punch = 0;
static int g_reverse_is_gbc = 0;   /* 0 = GBA 240x160x5, 1 = GB/GBC 160x144x6, 2 = SNES, 3 = Genesis */
volatile int g_dbg_arm_cnt;   /* incremented each time the driver arms the reverse */

static void reverse_show_now(void);

/* Called by the driver on "Close" with the last game frame; armed here, consumed by
 * the reverse-punch block at the top of gba_snes_menu_run. */
void gba_menu_arm_reverse(const unsigned short *game_frame)
{
	g_dbg_arm_cnt++;
	if (game_frame) {
		memcpy((void *)(uintptr_t)GBA_GAME_FREEZE_PA, game_frame, 240u * 160u * 2u);
		arch_clean_cache_range(GBA_GAME_FREEZE_PA, 240u * 160u * 2u);
		g_reverse_punch = 1;
		g_reverse_is_gbc = 0;
		reverse_show_now();
	}
}

/* GB/GBC variant: the frozen frame is 160x144 (the reverse renders it at 6x). */
void gbc_menu_arm_reverse(const unsigned short *game_frame)
{
	g_dbg_arm_cnt++;
	if (game_frame) {
		memcpy((void *)(uintptr_t)GBA_GAME_FREEZE_PA, game_frame, 160u * 144u * 2u);
		arch_clean_cache_range(GBA_GAME_FREEZE_PA, 160u * 144u * 2u);
		g_reverse_punch = 1;
		g_reverse_is_gbc = 1;
		reverse_show_now();
	}
}

/* ---- LK / driver primitives (externs; no LK headers pulled in here) ---- */
extern unsigned int *ayaneo_canvas_back(unsigned int *pitch_w, unsigned int *W, unsigned int *H);
extern void ayaneo_canvas_present(void);
extern void ayaneo_fill(unsigned int *buf, unsigned int pitch_w,
			int x, int y, int w, int h, unsigned int argb);
extern void ayaneo_fill_blend(unsigned int *buf, unsigned int pitch_w,
			      int x, int y, int w, int h, unsigned int argb, int alpha);
extern void mtk_wdt_restart(void);
/* Aspect-aware full-screen prerender (writes GBA_GAME_FULL_PA = 0x55900000), identical to the
 * launch forward-punch and the live SNES display geometry - reused for the reverse so the frozen
 * frame shrinks from EXACTLY what was last on screen (same size/aspect), not a centred integer box. */
extern void ayaneo_snes_punch_prerender(const unsigned short *pix, unsigned sw, unsigned sh, unsigned spitch_px);
extern int  zunzip(unsigned char *src, unsigned long *lenp, void *dst, int dstlen, int offset);
extern void ayaneo_set_cpu_mhz(unsigned int mhz);
extern unsigned int ayaneo_get_cpu_mhz(void);
extern void ayaneo_display_prepare(void);
extern void ayaneo_display_prepare_white(void);   /* whiteout handover (no black flash) */
extern void ayaneo_display_prepare(void);         /* the same, black (BIOS intro on black) */
extern int  ayaneo_get_intro_black(void);
extern void ayaneo_gbc_audio_init(void);
extern int  ayaneo_menu_audio_room(void);
extern void ayaneo_menu_audio_submit(const short *stereo, unsigned frames);
extern void ayaneo_menu_audio_silence(void);
extern int  ayaneo_get_mute_menu(void);
extern int  ayaneo_get_mute_bios(void);
extern void ayaneo_set_mute_menu(int v);
extern void ayaneo_set_mute_bios(int v);
extern void ayaneo_settings_save(void);
extern void ayaneo_menu_settings_persist(void);    /* persist to the card, off this thread */
extern int  ayaneo_present_skip_framedone;         /* 0 = present blocks on vsync */
extern int  ayaneo_wait_frame_done(void);          /* block one vsync WITHOUT re-latching the OVL */
extern unsigned int gpt4_get_current_tick(void);   /* 13 MHz free-running counter */
extern int  ayaneo_text(unsigned int *buf, unsigned int pitch_w, int x, int y,
			int scale, unsigned int argb, const char *s);

/* GBA button GPIOs (active-low), same panel as the SNES build's map */
extern int  mt_get_gpio_in(unsigned pin);
#define GP(n) (n)
#define K_LEFT 78
#define K_RIGHT 80
#define K_UP 89
#define K_DOWN 79
/* Konkr: the device tree labels match the shell (see gba_driver.c) */
#define K_A 82
#define K_B 83
#define K_START 90
#define K_SELECT 91
#define K_LB 92    /* GBA L shoulder = page jump back */
#define K_RB 81    /* GBA R shoulder = page jump forward */
#define K_X  84    /* the cap the user reads as X: Link for the game in focus, as in the Current theme */
#define K_Y  85    /* Y = cycle the system filter (the Current theme's Y searches) */
#define PRESSED(g) (mt_get_gpio_in(GP(g)) == 0)

extern int pmic_detect_powerkey(void);
extern void mt_power_off(void);

/* Volume / brightness control from the menu (same as the in-game poll): the two
 * hardware volume keys change volume; SELECT + a volume key changes brightness. A
 * small OSD bar is drawn over the menu, and the persist is deferred so the card
 * write does not stall the loop (mirror of gba_driver.c poll_volume). */
extern int  ayaneo_gbc_audio_volume_step(int dir);
extern int  ayaneo_brightness_step(int dir);
extern int  ayaneo_brightness_pct(void);
extern int  mtk_detect_key(unsigned short key);   /* HW keycode: 0x11 vol+, 0x00 vol- */
extern void ayaneo_settings_save(void);

/* Live debug metrics, read by the fastboot debug channel (emu/gba/menu_fastboot.c)
 * from its own thread while this menu runs. Plain globals: single writer (this
 * loop), racy reads are fine for diagnostics. */
volatile unsigned int g_dbg_render_us;     /* last snes_menu_render time (us) */
volatile unsigned int g_dbg_peak_us;       /* peak render over ~2s */
volatile unsigned int g_dbg_fps;           /* measured loop rate */
volatile unsigned int g_dbg_present_cnt;   /* frames actually presented (re-latched) */
volatile unsigned int g_dbg_hz1000;        /* measured panel refresh * 1000 (averaged) */
volatile int          g_menu_live;         /* 1 while the ROM-select menu loop is running (oem mode) */
volatile int          g_dbg_focus;         /* current focused game index */
volatile unsigned int g_dbg_boxart_ok;     /* per-ROM boxart tiles that decoded from SD */
volatile unsigned int g_dbg_boxart_tot;    /* ROMs the boxart preload attempted */

/* Debug input injection (fastboot `oem key:<name>`): drive the live menu over USB.
 * One button at a time, held a few frames so the menu edge-detects a clean press.
 * 0..9 = L R U D A B Select Start LB RB; -1 = none. */
volatile int          g_dbg_force_launch;   /* fastboot `oem launch`: force-launch focused ROM */
volatile int          g_dbg_snes_launch;    /* fastboot `oem snes-launch`: launch the first SNES ROM */
char                  g_dbg_snes_name[32];   /* ... whose name contains this (case insensitive), if set */
volatile int          g_dbg_launch_type;    /* ... of this console (GBA_CONSOLE_* + 1), 0 = SNES (oem launch) */

/* fastboot `oem key:<name>`: inject one button into the live menu for a few frames so
 * the menu edge-detects a clean press. g_dbg_key = code 0..9 (L R U D A B Sel Start LB
 * RB), g_dbg_key_hold = frames left to hold. g_dbg_peak_reset zeroes the peak tracker so
 * the next movement's peak render us is measured clean (set at the start of an inject). */
volatile int          g_dbg_key = -1;
volatile int          g_dbg_key_hold;
volatile unsigned int g_dbg_menu_frames, g_dbg_menu_long;   /* loop periods seen / over 20 ms since the last peak reset */
volatile int          g_dbg_peak_reset;

/* ---- menu volume / brightness (OSD + deferred persist) ---- */
static int      s_av_kind;        /* 0 none, 1 volume, 2 brightness */
static int      s_av_pct;         /* 0..100 for the bar */
static unsigned s_av_until;       /* 13 MHz tick the OSD hides */
static int      s_av_dirty;       /* a change is pending persist */
static unsigned s_av_tick;        /* 13 MHz tick of the last change */

/* Read the two hardware volume keys (edge-detected) and adjust volume, or
 * brightness when SELECT is held. Sets the OSD + marks the persist dirty. */
static void menu_av_poll(void)
{
	int sel = PRESSED(K_SELECT);
	int dir = ayaneo_volume_dir();

	{	/* LC and RC (pico_input.c's hotkeys) step the brightness as in a game: after three frames
		 * held, again after ~0.4 s, then every 5 frames */
		static int held;
		int b = pico_input_hot_down(PH_BRIGHT_UP) ? 1 : pico_input_hot_down(PH_BRIGHT_DN) ? -1 : 0;
		held = b ? held + 1 : 0;
		if (!dir && b && (held == 3 || (held >= 27 && (held - 27) % 5 == 0))) { dir = b; sel = 1; }
	}
	if (dir) {
		if (sel) {
			s_av_kind = 2;
			s_av_pct = ayaneo_brightness_step(dir);
		} else {
			s_av_kind = 1;
			s_av_pct = ayaneo_gbc_audio_volume_step(dir);   /* clamped 0..100 */
		}
		if (s_av_pct < 0) s_av_pct = 0; else if (s_av_pct > 100) s_av_pct = 100;
		s_av_until = gpt4_get_current_tick() + 19500000u;   /* ~1.5s */
		s_av_dirty = 1;
		s_av_tick = gpt4_get_current_tick();
	}

	/* flush the persist ~0.7s after the last change (off the key-repeat hot path) */
	if (s_av_dirty && (gpt4_get_current_tick() - s_av_tick) >= 9100000u) {
		s_av_dirty = 0;
		ayaneo_menu_settings_persist();
	}
}

/* Draw the volume/brightness OSD bar over the rendered menu while it is active. */
static void menu_av_draw(unsigned int *fb, unsigned int pitch, int W, int H)
{
	int bw = 420, bh = 46, bx, by, fillw;
	if (!s_av_kind) return;
	if ((int)(gpt4_get_current_tick() - s_av_until) >= 0) { s_av_kind = 0; return; }
	bx = (W - bw) / 2; by = H - 150;
	/* brightness = amber bar, volume = blue bar (so the two read apart without text) */
	ayaneo_fill(fb, pitch, bx - 8, by - 8, bw + 16, bh + 16, 0xE0101018u);   /* panel */
	ayaneo_fill(fb, pitch, bx, by, bw, bh, 0xFF303848u);                     /* track */
	fillw = bw * s_av_pct / 100; if (fillw < 0) fillw = 0; if (fillw > bw) fillw = bw;
	ayaneo_fill(fb, pitch, bx, by, fillw, bh, s_av_kind == 2 ? 0xFFF0A050u : 0xFF50A0F0u);
}

/* DRAM map (WB window [0x50000000,0x56000000) is all free during ROM-select). */
#define SNES_BLOB_PA   0x50000000u   /* decompressed pack (region ends at HOME_PA) */
#define SNES_HOME_PA   0x51800000u   /* home rnode pool (16MB) */
#define SNES_BG_PA     0x52800000u   /* bg rnode pool (2MB) */
#define SNES_COMP_PA   0x52A00000u   /* compressed staging (deflate, <=8MB) */
#define SNES_WP_PA     0x53200000u   /* wallpaper cache (1536*720*4 = 4.2MB) */
#define SNES_CHROME_PA 0x53700000u   /* static chrome cache (1280*960*4 = 4.7MB) */
#define SNES_WP43_PA   0x54000000u   /* 4:3 warped-wallpaper cache (2701*960*4 = 10.4MB, ends ~0x549E4400) */
#define SNES_CTILE_PA  0x54C00000u   /* (legacy cap-1 shared-tile region; unused with boxart) */
/*
 * Per-ROM boxart + the enlarged card-tile cache live in the WB-mapped
 * [0x4E,0x56)M window (0x56000000+ faults), and MUST NOT overlap the game/close
 * transition buffers, which are FIXED: reveal 0x55000000..+fb (fb=1280*960*4=
 * 0x4B0000), game freeze 0x55800000 (tiny), game-full 0x55900000..+fb. Earlier
 * these were sized into that territory (boxart at 0x54D00000 cap 90, ctile at
 * 0x55A40000), so a game->menu reverse-punch overwrote the tiles = corrupted
 * cards on exit. Repack into the disjoint gaps around the transition buffers:
 *   ctile   0x54A80000 .. 0x54FC6000  (cap 12, below the reveal buffer)
 *   reveal  0x55000000 .. 0x554B0000  (fixed)
 *   (boxart: was 0x55500000 .. 0x557E4000, cap 20; now at SNES_BOXART_PA below)
 *   freeze  0x55800000                (fixed, tiny)
 *   full    0x55900000 .. 0x55DB0000  (fixed)
 *   fct     0x55E00000 .. 0x55E70800  (after game-full)
 * Boxart tiles are on the SD card, never in lk_a.
 */
/* Konkr: the virtual 1280x853 menu canvas + rotated-frame scratch take 0x54800000..0x54C2A400
 * (mt_disp_drv.c), so the card tile cache moves up and shrinks to stay below the reveal buffer:
 * 8 * 320*360*4 = 3.5MB, 0x54C40000..0x54FC4000. */
#define SNES_CTILE2_PA   0x54C40000u
#define SNES_CTILE2_CAP  8
/* Per-ROM box art: 128 slots, a cache over the library (a card can hold thousands of games), each
 * game's art read into one when a menu shows it (gba_menu_boxart). The slots sit
 * right above the emulator scratch, in DRAM the preloader leaves free (0x56000000..0x7D000000, oem
 * meminfo), outside the window the LK maps at boot: mapped write-back on the menu's first entry.
 * The rewind ring maps the free DRAM above REWIND_SCRATCH_END (ayaneo_rewind.c), which starts past
 * these 20 MB: at 0x60000000 the slots were inside its arena, which reaches them after about 24
 * minutes of one game and wrote over the tiles. No core touches it, so the tiles survive a game and
 * are not read again on the way back. */
#define SNES_BOXART_PA   0x56000000u
/* Pico Advance: a cart's label on the shelf at the KPA's size (352 x 181, pa_shelf.h); the slots
 * still end inside the mapping with 1.3 MB left to stage a file in */
#define SNES_BOXART_SLOT 0x2F000u    /* bytes per tile slot (>= 352*181*3) */
#define SNES_BOXART_CAP  100         /* 100 * 0x2F000 = 0x125C000 */
#define SNES_BOXART_MAP  0x01400000u /* the mapping: 20 MB, whole 2 MB sections */
/* The Suspend Point List's four pictures (160 x 120 at most, RGB565 + alpha for the renderer, 57.6 KB
 * each) and the one being read after them: two slots' room past the art, theirs alone (the deflate
 * staging they first used is also the Link screen's backdrop, which reached over them). Read again
 * each time the list opens. */
#define SNES_POINTS_PA        (SNES_BOXART_PA + SNES_BOXART_CAP * SNES_BOXART_SLOT)
#define SNES_POINTS_ROOM      (2u * SNES_BOXART_SLOT)
/* a box art file is read here before it is spread into its slot: the rest of the mapping past the
 * slots, which nothing else uses, so the art can load while the BIOS intro runs a core */
#define SNES_BOXART_STAGE     (SNES_POINTS_PA + SNES_POINTS_ROOM)
#define SNES_BOXART_STAGE_MAX (SNES_BOXART_MAP - SNES_BOXART_CAP * SNES_BOXART_SLOT - SNES_POINTS_ROOM)
/* Konkr: the active (blue) card tiles, one per console type (8 x 320*360*4 = 0x384000), sit
 * above the 3:2 warped wallpaper cache (1800 x 640 x 4 at the 0.75 native scale ends at
 * 0x54465000) and below the menu canvas at 0x54800000: 0x54470000..0x547F4000. A held scroll
 * across mixed console types then never re-renders a focused tile (2.7 ms each). */
#define SNES_FCT_PA      0x54470000u
#define SNES_FCT_CAP     8
#define HOME_CAP       (16u * 1024 * 1024 / (unsigned)sizeof(snes_rnode))
#define BG_CAP         (2u  * 1024 * 1024 / (unsigned)sizeof(snes_rnode))

static int s_show_hud;   /* perf HUD off by default; Start+Select toggles it */
static int s_hud_combo;  /* edge-latch for the toggle combo */

/* The roster's tables, sized for the library (PICO_GAMES_MAX, in its window): the cleaned names
 * and a pointer table for the menu, the console types. */
static char          (*s_names)[128];
static const char   **s_nameptr;
static unsigned char *s_types;      /* per-ROM console type (GBA_CONSOLE_*) for badges */

/* System filter (press X to cycle All -> each present system -> All). The menu is fed a
 * FILTERED VIEW of the roster; s_vmap maps a view index back to the full roms[] index so a
 * launch returns the right game. The view name/type tables are compact copies of the full
 * s_nameptr / s_types tables; the box art comes through classic_art. */
static const char   **s_vnameptr;
static unsigned char *s_vtypes;
static snes_img_entry *s_vboxart;   /* all w=0: marks per-ROM art for the menu, read through classic_art */
static unsigned short *s_vmap;
static unsigned short *s_vorder;    /* the menu's order array */
/* Box art of every game: where its .ART is on the card (found once a power on by art_index, so
 * reading one is a run of clusters, no folder walk), and the slot holding it, if any. */
struct art_loc { uint32_t clus, size; uint8_t nofat : 1, unread : 1, state; uint16_t slot; };
/* not indexed (read through the folder), none (unread: the card could not be read, so it may have one:
 * no label is made for the game), on the card */
enum { ART_UNKNOWN, ART_NONE, ART_CARD };
#define ART_NO_SLOT 0xFFFFu
static struct art_loc *s_art;
static snes_img_entry *s_boxart_full;       /* per game: its art in a slot, w=0 when not in memory */
static int            s_slot_game[SNES_BOXART_CAP];   /* the game each slot holds, -1 none */
static unsigned int   s_slot_stamp[SNES_BOXART_CAP], s_art_clock;
static int            s_art_n;              /* the games the tables describe */
static unsigned int   s_art_sig;            /* and the list they were made for */
static int            s_art_stale;          /* new art on the card for the same list: index it again */
/* box art arrived for games already listed (the Network tab's box art): the next menu run reads
 * the card's art afresh */
void gba_menu_art_forget(void) { s_art_stale = 1; }
/* games of the list the art index found no art for (the Network tab's box art count); -1 before
 * the index is made */
int gba_menu_art_missing(void)
{
	int i, n = 0;
	if (!s_art_sig) return -1;
	for (i = 0; i < s_art_n; i++) if (s_art[i].state == ART_NONE && !s_art[i].unread) n++;
	return n;
}
static int            s_art_budget = 1;     /* art reads allowed in this frame (gba_menu_boxart_budget) */
static int            s_art_pending;        /* a menu asked for art past the budget: draw again */
volatile unsigned int g_dbg_boxart_ms;      /* oem diag: the last box art load, ms */
static snes_pack      s_boxart_full_pk;
static int            s_boxart_mapped;      /* the art slots' memory (and the pictures') is mapped */
static int            s_have_boxart;
/* The classic theme's Language page holds the first eight languages, in a grid ordered by row
 * (language01, language05, language02, ...); the others leave the classic theme in English, as its
 * fonts have no glyphs for their scripts. */
static const char *const k_lang_locale[8] = { "usa_en", "eur_fr", "eur_de", "eur_es", "eur_it", "eur_nl", "eur_pt", "eur_ru" };
/* Whether a game being opened carries on from its suspend point (1) or starts from its battery save
 * (0): as Resume on Game Open says, and always the game Resume on Power On brought back, until a game
 * was played (its first start may fail). */
static char s_launch_resumes[128];   /* the game brought back: its name */
int gba_launch_resumes(const gba_rom_entry *rom)
{
	extern int ayaneo_get_resume_on_open(void);
	return !strcmp(rom->name, s_launch_resumes) || ayaneo_get_resume_on_open();
}
/* The menu theme in use: the hash of its name, as saved. Nothing saved yet (0) is the Current
 * theme, the default; Classic is saved by its own name once picked. */
unsigned int gba_menu_theme(void)
{
	return snes_hash("current");   /* one look: its in-game menu is the one-page Pico Advance menu */
}

/* The tables are taken by whoever asks first: the listing's thread (its box art, during the intro)
 * or a menu. Both may ask at once, so one takes them under a lock and the other waits for it:
 * unguarded, the listing's thread (low priority, often halfway when the menu came) went on to take
 * a second set after the menu had indexed its art into the first, and every game's art read as
 * missing from then on. */
static int tables_take(void);
static mutex_t s_tables_mtx;
static volatile int s_tables_mtx_up;
static int tables_alloc(void)
{
	static volatile int s_ok = -1;
	int ok;
	if (s_ok >= 0) return s_ok;
	enter_critical_section();
	if (!s_tables_mtx_up) { mutex_init(&s_tables_mtx); s_tables_mtx_up = 1; }
	exit_critical_section();
	mutex_acquire(&s_tables_mtx);
	if (s_ok < 0) s_ok = tables_take();
	ok = s_ok;
	mutex_release(&s_tables_mtx);
	return ok;
}
/* (tables_alloc, once, under its lock) */
static int tables_take(void)
{
	s_names = (char (*)[128])pico_lib_alloc(PICO_GAMES_MAX * 128u);
	s_nameptr = (const char **)pico_lib_alloc(PICO_GAMES_MAX * (unsigned)sizeof(char *));
	s_types = (unsigned char *)pico_lib_alloc(PICO_GAMES_MAX);
	s_vnameptr = (const char **)pico_lib_alloc(PICO_GAMES_MAX * (unsigned)sizeof(char *));
	s_vtypes = (unsigned char *)pico_lib_alloc(PICO_GAMES_MAX);
	s_vboxart = (snes_img_entry *)pico_lib_alloc(PICO_GAMES_MAX * (unsigned)sizeof(snes_img_entry));
	s_vmap = (unsigned short *)pico_lib_alloc(PICO_GAMES_MAX * 2u);
	s_vorder = (unsigned short *)pico_lib_alloc(PICO_GAMES_MAX * 2u);
	s_art = (struct art_loc *)pico_lib_alloc(PICO_GAMES_MAX * (unsigned)sizeof(struct art_loc));
	s_boxart_full = (snes_img_entry *)pico_lib_alloc(PICO_GAMES_MAX * (unsigned)sizeof(snes_img_entry));
	return s_names && s_nameptr && s_types && s_vnameptr && s_vtypes && s_vboxart && s_vmap && s_vorder &&
	       s_art && s_boxart_full;
}

/* Reverse punch-hole: render the current menu to the SNAP reveal buffer, then shrink
 * the frozen game frame (GBA_GAME_FREEZE_PA) into a hole over `ms`, revealing the menu.
 * Shared by the close-re-entry path and the `oem rev` isolation test. Captures its own
 * frames if a motion capture is armed (g_cap_want) so the transition is inspectable. */
volatile int g_dbg_reverse_ran;
/* One frame of menu input, shared by every menu theme: the buttons and the left stick,
 * debounced, Start+Select as the perf HUD toggle, and the key injected over USB (oem nav). */
void gba_menu_read_input(snes_input *in)
{
	extern unsigned ayaneo_menu_debounce(unsigned raw, unsigned *hist);
	extern unsigned int ayaneo_joypad_dpad(void);
	extern void ayaneo_joypad_poll(void);
	enum { DL=1, DR=2, DU=4, DD=8, DA=16, DB=32, DST=64, DSE=128, DLB=256, DRB=512, DX=1024, DY=2048 };
	static unsigned mhist[3];	/* >= MENU_DEBOUNCE-1 words */
	unsigned raw = 0, deb, jd;
	int cs, csel;
	/* Maximum debounce (the same agreement as the Pico menu): reject contact bounce and line
	 * glitches so no stray move or launch fires. Build a raw mask, debounce, then unpack. */
	ayaneo_joypad_poll();   /* refresh the stick cache once a frame */
	if (PRESSED(K_LEFT))  raw |= DL;
	if (PRESSED(K_RIGHT)) raw |= DR;
	if (PRESSED(K_UP))    raw |= DU;
	if (PRESSED(K_DOWN))  raw |= DD;
	if (PRESSED(K_A))     raw |= DA;
	if (PRESSED(K_B))     raw |= DB;
	if (PRESSED(K_START)) raw |= DST;
	if (PRESSED(K_SELECT))raw |= DSE;
	if (PRESSED(K_LB))    raw |= DLB;
	if (PRESSED(K_RB))    raw |= DRB;
	if (PRESSED(K_X))     raw |= DX;
	if (PRESSED(K_Y))     raw |= DY;
	/* The left stick moves too: the joypad D-pad bits (JOY_UP=1, DOWN=2, LEFT=4, RIGHT=8) onto
	 * this layout (DL=1, DR=2, DU=4, DD=8); deadzoned, so a centred stick adds nothing. */
	jd = ayaneo_joypad_dpad();
	if (jd & 0x04u) raw |= DL;
	if (jd & 0x08u) raw |= DR;
	if (jd & 0x01u) raw |= DU;
	if (jd & 0x02u) raw |= DD;
	deb = ayaneo_menu_debounce(raw, mhist);
	{ extern int pico_sleep_swallow(void); if (pico_sleep_swallow()) deb = 0; }   /* Auto sleep: the screen off, or the press that woke it */
	in->left = !!(deb & DL); in->right = !!(deb & DR);
	in->up = !!(deb & DU); in->down = !!(deb & DD);
	in->a = !!(deb & DA); in->b = !!(deb & DB);
	in->lb = !!(deb & DLB); in->rb = !!(deb & DRB);
	in->x = !!(deb & DX); in->y = !!(deb & DY);
	/* Start+Select held together toggles the perf HUD and is consumed so it does not also
	 * launch or sort; pressed alone they behave normally. Once the combo engages, keep
	 * swallowing whichever button lingers until both release, or lifting Select while still
	 * holding Start would fire a launch. */
	cs = !!(deb & DST); csel = !!(deb & DSE);
	if (cs && csel) {
		if (!s_hud_combo) s_show_hud = !s_show_hud;
		s_hud_combo = 1;
		in->start = 0; in->select = 0;
	} else if (s_hud_combo && (cs || csel)) {
		in->start = 0; in->select = 0;   /* combo still releasing */
	} else {
		s_hud_combo = 0;
		in->start = cs; in->select = csel;
	}
	/* fastboot-injected key: OR one button on for g_dbg_key_hold frames. */
	if (g_dbg_key_hold > 0) {
		int *b[12] = { &in->left, &in->right, &in->up, &in->down, &in->a,
			       &in->b, &in->select, &in->start, &in->lb, &in->rb, &in->x, &in->y };
		if (g_dbg_key >= 0 && g_dbg_key < 12) *b[g_dbg_key] = 1;
		g_dbg_key_hold--;
	}
	{ extern int pico_sleep_swallow(void); if (pico_sleep_swallow()) memset(in, 0, sizeof *in); }   /* (an injected key too) */
}

static void reverse_punch_shrink(void);
/* The closing transition's snapshot and, when set, where its frames are composed (the canvas
 * otherwise): a theme moves them to buffers of its own (gba_menu_reverse_buffers). */
static const uint32_t *s_rev_snap = (const uint32_t *)GBA_REVERSE_SNAP_PA;
static unsigned int *s_rev_dst;
void gba_menu_reverse_buffers(uint32_t *snap, unsigned int *dst)
{
	s_rev_snap = snap ? snap : (const uint32_t *)GBA_REVERSE_SNAP_PA;
	s_rev_dst = dst;
}
/* ---- box art: an index of the card, a cache of slots ----------------------------------------
 * At the first menu of a power on (the listing's thread runs it during the BIOS intro), PNGs put on
 * the card become .ART (pico_artimport.c), then every boxart folder the games use is listed once
 * and each game told where its .ART is. The 128 slots hold what the menus show: the first games of
 * each system are read in then, the rest when a menu asks (gba_menu_boxart, classic_art), the slot
 * used longest ago making room. A menu is let read one a frame (a run of clusters, a few ms), so a
 * scroll never stalls; what waits is drawn as the placeholder and comes in the frames after. */
static mutex_t s_boxart_mtx;
static volatile int s_boxart_mtx_up;
static void art_lock(void)
{
	enter_critical_section();
	if (!s_boxart_mtx_up) { mutex_init(&s_boxart_mtx); s_boxart_mtx_up = 1; }
	exit_critical_section();
	mutex_acquire(&s_boxart_mtx);
}
static void art_unlock(void) { mutex_release(&s_boxart_mtx); }

/* the list's hash; without game skip, unless that is -1 */
static unsigned int list_sig(const gba_rom_entry *roms, int nrom, int skip)
{
	unsigned int h = 2166136261u ^ (unsigned)(nrom - (skip >= 0));
	int i;
	for (i = 0; i < nrom; i++) {
		const char *c;
		if (i == skip) continue;
		h = (h ^ roms[i].type ^ (roms[i].dir << 8)) * 16777619u;
		for (c = roms[i].name; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
	}
	return h | 1u;
}

/* the index's hash of (folder, name): two independent 32 bit hashes stand for the name */
struct art_ent { uint32_t h1, h2, clus, size; uint8_t nofat, used; };
static void name_hashes(int dir, const char *nm, uint32_t *h1, uint32_t *h2)
{
	uint32_t a = 2166136261u ^ (uint32_t)dir, b = 5381u + (uint32_t)dir * 33u;
	for (; *nm; nm++) {
		unsigned char c = (unsigned char)*nm;
		if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
		a = (a ^ c) * 16777619u;
		b = b * 33u + c;
	}
	*h1 = a; *h2 = b;
}
static struct art_ent *ent_slot(struct art_ent *t, uint32_t mask, uint32_t h1, uint32_t h2)
{
	uint32_t i = (h1 ^ (h2 << 7)) & mask;
	while (t[i].used && (t[i].h1 != h1 || t[i].h2 != h2)) i = (i + 1u) & mask;
	return &t[i];
}
static int ends_art(const char *n)
{
	int L = (int)strlen(n);
	return L > 4 && n[L - 4] == '.' && (n[L - 3] | 32) == 'a' && (n[L - 2] | 32) == 'r' && (n[L - 1] | 32) == 't';
}
static int path_eq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++)
		if ((*a >= 'A' && *a <= 'Z' ? *a + 32 : *a) != (*b >= 'A' && *b <= 'Z' ? *b + 32 : *b)) return 0;
	return *a == *b;
}
volatile unsigned int g_dbg_artidx_ms, g_dbg_artidx_files;   /* oem diag: the index, ms and .ART files */
/* Where each game's .ART is: its own folder's boxart, then /roms/<system>/boxart. Without the
 * scratch memory the games stay ART_UNKNOWN and are read through the folders. */
static void art_index(fat_vol *v, const gba_rom_entry *roms, int nrom)
{
	extern void *ayaneo_import_arena(unsigned int *size);
	unsigned int sz, t0 = gpt4_get_current_tick(), files = 0;
	struct art_ent *t = (struct art_ent *)ayaneo_import_arena(&sz);
	uint32_t mask = 1u << 18;
	char dirs[80][112];
	uint8_t bad[80];	/* the folder could not be read to its end */
	int nd = 0, i, j, rd_id[64], home_id[9];
	if (!t) return;
	while (mask * sizeof *t > sz) mask >>= 1;
	memset(t, 0, mask * sizeof *t);
	mask--;
	for (i = 0; i < 64; i++) rd_id[i] = -1;
	for (i = 0; i < 9; i++) home_id[i] = -1;
	/* the folders to list, each once: the boxart beside each game folder, and the home ones */
	for (i = 0; i < nrom; i++) {
		int d = roms[i].dir < 64 ? roms[i].dir : 0, ty = roms[i].type < 9 ? roms[i].type : 0;
		if (rd_id[d] < 0) {
			char p[112];
			gba_boxart_dir(&roms[i], p, sizeof p);
			for (j = 0; j < nd && !path_eq(dirs[j], p); j++) ;
			if (j == nd && nd < 80) strcpy(dirs[nd++], p);
			rd_id[d] = j < 80 ? j : 0;
		}
		if (home_id[ty] < 0 && gba_boxart_home_dir(ty)) {
			const char *p = gba_boxart_home_dir(ty);
			for (j = 0; j < nd && !path_eq(dirs[j], p); j++) ;
			if (j == nd && nd < 80) strcpy(dirs[nd++], p);
			home_id[ty] = j < 80 ? j : 0;
		}
	}
	for (j = 0; j < nd; j++) {
		fat_dir d;
		fat_dirent e;
		int r = fat_opendir(v, dirs[j], &d);
		bad[j] = r == FAT_EIO;
		if (r != 0) continue;
		while (fat_readdir(&d, &e)) {
			uint32_t h1, h2;
			struct art_ent *x;
			if (e.is_dir || e.size < 12 || !ends_art(e.name)) continue;
			if (files >= (mask + 1u) / 2u) break;   /* half full: enough */
			name_hashes(j, e.name, &h1, &h2);
			x = ent_slot(t, mask, h1, h2);
			if (x->used) continue;
			x->h1 = h1; x->h2 = h2; x->clus = e.first_clus; x->size = e.size; x->nofat = e.ex_nofat; x->used = 1;
			files++;
		}
		if (d.end == 2) bad[j] = 1;
	}
	for (i = 0; i < nrom; i++) {
		int d = roms[i].dir < 64 ? roms[i].dir : 0, ty = roms[i].type < 9 ? roms[i].type : 0, k, f;
		struct art_ent *x = 0;
		char nm[288], legacy[128];
		int other = gba_sd_legacy_own(roms[i].name, legacy, sizeof legacy);
		/* own folder, home folder; the name, then its older cut form; then the same with each
		 * character outside ASCII as '_', as versions before 1.1 named the .ART, when no other game
		 * has that form */
		for (k = 0; k < (other ? 8 : 4) && !x; k++) {
			int dir = (k & 1) ? home_id[ty] : rd_id[d];
			uint32_t h1, h2;
			if (dir < 0 || ((k & 1) && dir == rd_id[d])) continue;
			gba_sd_file_name(k >= 4 ? legacy : roms[i].name, "ART", nm, sizeof nm, (k & 2) != 0);
			name_hashes(dir, nm, &h1, &h2);
			x = ent_slot(t, mask, h1, h2);
			if (!x->used) x = 0;
		}
		f = x != 0;
		s_art[i].state = f ? ART_CARD : ART_NONE;
		s_art[i].clus = f ? x->clus : 0;
		s_art[i].size = f ? x->size : 0;
		s_art[i].nofat = f ? x->nofat : 0;
		s_art[i].unread = !f && (bad[rd_id[d]] || (home_id[ty] >= 0 && bad[home_id[ty]]));
	}
	g_dbg_artidx_ms = (gpt4_get_current_tick() - t0) / 13000u;
	g_dbg_artidx_files = files;
}

/* game g's art into a slot (the free one, or the one used longest ago); 0 when it is there */
static int art_read(fat_vol *v, const gba_rom_entry *roms, int g)
{
	unsigned char *region = (unsigned char *)SNES_BOXART_PA, *scratch = (unsigned char *)SNES_BOXART_STAGE;
	struct art_loc *a = &s_art[g];
	int s, k, ok = 0;
	unsigned int off;
	if (a->state == ART_NONE) return -1;
	for (s = 0, k = 1; k < SNES_BOXART_CAP; k++)
		if (s_slot_game[s] >= 0 && (s_slot_game[k] < 0 || (int)(s_slot_stamp[k] - s_slot_stamp[s]) < 0)) s = k;
	if (s_slot_game[s] >= 0) {	/* the game there gives it up */
		int old = s_slot_game[s];
		s_boxart_full[old].w = 0;
		s_art[old].slot = ART_NO_SLOT;
		s_slot_game[s] = -1;
	}
	off = (unsigned)s * SNES_BOXART_SLOT;
	if (a->state == ART_CARD) {
		fat_file f;
		uint32_t n = a->size < SNES_BOXART_STAGE_MAX ? a->size : SNES_BOXART_STAGE_MAX;
		unsigned short w = 0, h = 0;
		fat_file_at(&f, v, a->clus, a->size, a->nofat);
		a->unread = fat_read(&f, 0, scratch, n) != n;
		if (!a->unread && gba_boxart_decode(scratch, n, region + off, SNES_BOXART_SLOT, &w, &h) == 0) {
			s_boxart_full[g].w = w; s_boxart_full[g].h = h;
			s_boxart_full[g].flags = SNES_IMG_RGB565;
			s_boxart_full[g].pad = (uint16_t)gba_boxart_shell(scratch, n);	/* the cart's shell */
			s_boxart_full[g].pixels = off;
			ok = 1;
		}
	} else {	/* not indexed: through the folders, as before */
		int r = gba_boxart_load_sd(v, &roms[g], scratch, SNES_BOXART_STAGE_MAX, region + off, SNES_BOXART_SLOT,
					   off, &s_boxart_full[g]);
		ok = r == 0;
		a->unread = r == FAT_EIO;
	}
	if (!ok) { a->state = ART_NONE; s_boxart_full[g].w = 0; return -1; }
	a->slot = (uint16_t)s;
	s_slot_game[s] = g;
	s_slot_stamp[s] = ++s_art_clock;
	return 0;
}

static const gba_rom_entry *s_art_roms;

/* Get the box art ready for the menus: the PNG import, the index and the first slots, once for
 * each list of games (the listing's thread runs it during the intro; a menu that comes first waits
 * for it here). Returns the games that have art. Shared by every menu theme. */
int gba_menu_boxart_load(const gba_rom_entry *roms, int nrom)
{
	fat_vol *vol = gba_sd_menu_vol();
	unsigned int t0 = gpt4_get_current_tick(), sig;
	int i, any = 0;
	if (!tables_alloc()) return 0;
	if (nrom > PICO_GAMES_MAX) nrom = PICO_GAMES_MAX;
	art_lock();
	{	/* PNGs put on the card since the last power on become .ART first */
		static int s_imported;
		if (!s_imported && vol) { s_imported = 1; pico_artimport_run(vol, roms, nrom); }
	}
	if (!s_boxart_mapped)
		s_boxart_mapped = arch_mmu_map(SNES_BOXART_PA, SNES_BOXART_PA,
					       MMU_MEMORY_TYPE_NORMAL_WRITE_BACK | MMU_MEMORY_AP_P_RW_U_NA,
					       SNES_BOXART_MAP) == 0;
	s_boxart_full_pk.base = (unsigned char *)SNES_BOXART_PA;
	sig = list_sig(roms, nrom, -1);
	s_art_roms = roms;
	if ((sig != s_art_sig || s_art_stale) && vol && s_boxart_mapped) {	/* a new list (or new art): index it, fill the slots */
		int ty, got;
		s_art_sig = sig;
		s_art_stale = 0;
		s_art_n = nrom;
		for (i = 0; i < SNES_BOXART_CAP; i++) s_slot_game[i] = -1;
		for (i = 0; i < nrom; i++) {
			s_art[i].state = ART_UNKNOWN; s_art[i].slot = ART_NO_SLOT;
			s_boxart_full[i].w = 0;
		}
		art_index(vol, roms, nrom);
		/* the first games with art of every system, in turn, as many as the slots hold: what
		 * a library shows when it opens */
		{
			int cur[9] = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
			for (got = 0; got < SNES_BOXART_CAP; ) {
				int took = 0;
				for (ty = 0; ty < 9 && got < SNES_BOXART_CAP; ty++) {
					while (cur[ty] < nrom && (roms[cur[ty]].type != ty || s_art[cur[ty]].state == ART_NONE))
						cur[ty]++;
					if (cur[ty] >= nrom) continue;
					took = 1;
					if (art_read(vol, roms, cur[ty]) == 0) got++;
					cur[ty]++;
				}
				if (!took) break;
			}
		}
	}
	for (i = 0; i < s_art_n; i++) if (s_art[i].state != ART_NONE) any++;
	s_have_boxart = any > 0;
	g_dbg_boxart_ms = (gpt4_get_current_tick() - t0) / 13000u;
	g_dbg_boxart_ok = (unsigned)any;	/* reported via oem diag bx=ok/tot */
	g_dbg_boxart_tot = (unsigned)s_art_n;
	art_unlock();
	return any;
}

/* Game i of the list was deleted, and the card is about to be listed again: the others keep their
 * art, when that list is this one without i (gba_menu_boxart_load's hash; else it indexes afresh). */
void gba_menu_boxart_drop(const gba_rom_entry *roms, int i)
{
	int k;
	if (!s_art || i < 0 || i >= s_art_n) return;
	art_lock();
	s_art_sig = list_sig(roms, s_art_n, i);
	if (s_art[i].slot != ART_NO_SLOT) s_slot_game[s_art[i].slot] = -1;
	for (k = 0; k < SNES_BOXART_CAP; k++) if (s_slot_game[k] > i) s_slot_game[k]--;
	s_art_n--;
	memmove(s_art + i, s_art + i + 1, (size_t)(s_art_n - i) * sizeof *s_art);
	memmove(s_boxart_full + i, s_boxart_full + i + 1, (size_t)(s_art_n - i) * sizeof *s_boxart_full);
	art_unlock();
}

/* A menu's art reads in this frame: 1 normally, 0 while a list scrolls fast (the art comes once it
 * slows). Art past it is drawn as the placeholder and gba_menu_boxart_pending says so. */
void gba_menu_boxart_budget(int n) { s_art_budget = n; }
int gba_menu_boxart_pending(void) { int p = s_art_pending; s_art_pending = 0; return p; }

/* game i's art in a slot, reading it when the frame's budget allows; NULL for none (yet) */
static const snes_img_entry *art_get(int i)
{
	fat_vol *vol;
	if (!s_art || i < 0 || i >= s_art_n) return 0;
	if (s_art[i].slot != ART_NO_SLOT) {
		s_slot_stamp[s_art[i].slot] = ++s_art_clock;
		return &s_boxart_full[i];
	}
	if (s_art[i].state == ART_NONE || !(vol = gba_sd_menu_vol())) return 0;
	if (s_art_budget <= 0) { s_art_pending = 1; return 0; }
	s_art_budget--;
	art_lock();
	if (s_art[i].slot == ART_NO_SLOT) art_read(vol, s_art_roms, i);
	art_unlock();
	return s_art[i].slot != ART_NO_SLOT ? &s_boxart_full[i] : 0;
}

/* Game i's box art (gba_menu_boxart_load): the RGB565 + A8 interleaved pixels and their size,
 * or NULL without art (or before it is read: then gba_menu_boxart_pending). */
const unsigned char *gba_menu_boxart(int i, unsigned int *w, unsigned int *h)
{
	const snes_img_entry *e = art_get(i);
	if (!e || !e->w) return 0;
	if (w) *w = e->w;
	if (h) *h = e->h;
	return (const unsigned char *)SNES_BOXART_PA + e->pixels;
}
/* game i has new art on the card (pico_labels.c): looked for again through its folders */
void gba_menu_boxart_forget_one(int i)
{
	if (!s_art || i < 0 || i >= s_art_n) return;
	art_lock();
	if (s_art[i].slot != ART_NO_SLOT) {
		s_slot_game[s_art[i].slot] = -1;
		s_art[i].slot = ART_NO_SLOT;
	}
	s_boxart_full[i].w = 0;
	s_art[i].state = ART_UNKNOWN;
	s_have_boxart = 1;
	art_unlock();
}
/* the cart shell game i's label names (gba_boxart_shell), 0 while its art is not read */
int gba_menu_boxart_shell(int i)
{
	return s_art && i >= 0 && i < s_art_n && s_boxart_full[i].w ? s_boxart_full[i].pad : 0;
}
/* oem diag: game i's art as the cache has it (state 0 not looked for, 1 none, 2 on the card; the
 * slot it is read into, -1 none; its size); -1 when there is no such game */
int gba_menu_boxart_probe(int i, int *state, int *slot, int *w, int *h)
{
	if (!s_art || i < 0 || i >= s_art_n) return -1;
	*state = s_art[i].state; *slot = s_art[i].slot == ART_NO_SLOT ? -1 : s_art[i].slot;
	*w = s_boxart_full[i].w; *h = s_boxart_full[i].h;
	return 0;
}
/* does game i have art on the card (read or not; also when the card could not be read for it) */
int gba_menu_boxart_has(int i)
{
	return s_art && i >= 0 && i < s_art_n && (s_art[i].state != ART_NONE || s_art[i].unread);
}

/* Present the frame the menu drew into the canvas: the power-hold bar on top, then the present
 * (every frame, at a steady cadence: a skipped present shifts the phase of the next one against
 * the scan and rolls a band through the picture), then power off when the key was held long
 * enough. Shared by every menu theme. */
void gba_menu_present(void)
{
	extern void ayaneo_power_bar_draw(unsigned int *buf, unsigned int pitch, unsigned int W, unsigned int H);
	extern int ayaneo_power_hold(int menu_open, int use_overlay);
	extern void pico_battery_label(void);
	extern int pico_battery_left(void);
	unsigned int bp, bw, bh;
	unsigned int *bb = ayaneo_canvas_back(&bp, &bw, &bh);
	pico_battery_label();                    /* the empty battery's label, under the bar */
	ayaneo_power_bar_draw(bb, bp, bw, bh);   /* power hold: the bar goes into this frame */
	ayaneo_canvas_present();
	{ extern void pico_ra_menu_tick(void); pico_ra_menu_tick(); }   /* RetroAchievements: its server calls, in any theme */
	{ extern void netsvc_stall_watch(void); netsvc_stall_watch(); }
	g_dbg_present_cnt++;
	mtk_wdt_restart();
	{	/* LK runs the highest priority thread that is ready, and the menus draw every refresh
		 * with no time to spare before it: the low priority threads (the settings writer, the
		 * card writer, the power LED) ran only once a game left the CPU idle, so a setting
		 * changed in the menu was not on the card until then. A moment each frame while one has
		 * work, and a millisecond now and then for the rest. */
		extern int ayaneo_settings_persist_pending(void);
		extern int card_writer_pending(void) __attribute__((weak));
		static unsigned int n;
		if (ayaneo_settings_persist_pending() || (card_writer_pending && card_writer_pending())) thread_sleep(2);
		else if (++n % 30u == 0) thread_sleep(1);
		/* and every frame, the threads of the menu's own priority (the fastboot thread, the
		 * network service) a turn: LK puts a woken or interrupted thread at the front of the
		 * queue, so without this a ready fastboot thread could wait behind the menu for
		 * minutes. Back at once when nobody else is ready. */
		thread_yield();
	}
	extern int pico_sleep_tick(int busy), lui_busy_screen(void);
	extern int pico_labels_progress(int *done, int *total) __attribute__((weak));
	int lab_d, lab_t;
	/* Auto sleep on the shelf: the screen off, then off on battery (busy: a link screen, labels
	 * being made); the empty battery: off whatever is on the screen */
	if (ayaneo_power_hold(0, 0) || pico_battery_left() == 0 ||
	    pico_sleep_tick(lui_busy_screen() || (pico_labels_progress && pico_labels_progress(&lab_d, &lab_t))) == 2) {
		/* Powering off from the menu: the next boot lands on the menu, whatever record a game
		 * left, and a volume or brightness change still waiting for its deferred write is
		 * saved too; the write is waited for (the writer thread only runs while we sleep). */
		extern void ayaneo_resume_clear(void), ayaneo_settings_persist_flush(void), ayaneo_power_off_now(void);
		ayaneo_resume_clear();
		s_av_dirty = 0;
		ayaneo_menu_settings_persist();
		ayaneo_settings_persist_flush();
		ayaneo_power_off_now();
	}
}
void gba_menu_av_poll(void) { menu_av_poll(); }
void gba_menu_av_draw(unsigned int *fb, unsigned int pitch, int W, int H) { menu_av_draw(fb, pitch, W, H); }

/* Returning from a closed game: render one menu frame into the canvas (render), keep it as the
 * reveal, then shrink the frozen last game frame into a hole so the menu appears around it, the
 * mirror of the launch transition. Every menu theme passes its own render. */
void gba_menu_reverse_punch(void (*render)(void))
{
	unsigned int cp, cw, ch;
	unsigned int *cfb;
	render();
	cfb = ayaneo_canvas_back(&cp, &cw, &ch);
	memcpy((void *)(uintptr_t)GBA_REVERSE_SNAP_PA, cfb, (size_t)cp * ch * 4);
	reverse_punch_shrink();
}
/* The same with the reveal drawn straight into the transition's snapshot (pitch as the canvas):
 * on the Konkr the frozen game on screen is shown from memory the canvas shares, so drawing the
 * reveal into the canvas showed it for a moment, turned and in halves. */
void gba_menu_reverse_into(void (*render)(uint32_t *snap, unsigned int pitch))
{
	unsigned int cp, cw, ch;
	(void)ayaneo_canvas_back(&cp, &cw, &ch);
	render((uint32_t *)s_rev_snap, s_rev_dst ? cw : cp);
	reverse_punch_shrink();
}
/* the frozen game, prerendered full screen for the closing transition (where g_punch_game_full says) */
static int s_rev_prerendered;
static void reverse_prerender(void)
{
	/* Pre-convert the FROZEN game to a full-screen BGRA buffer ONCE, so each shrink
	 * frame is just memcpy (gba_punch_composite_pre) = ~5ms not ~50ms. FRAME-paced
	 * over a fixed count so the shrink is a smooth, visible 60fps sequence. */
	if (g_reverse_is_gbc == 1) {
		/* GB/GBC: the display driver bakes the frame with the geometry the live path showed
		 * (integer 6x centred on the pairmini; the logical-screen rect mapped onto the virtual
		 * canvas on the Konkr), so the reverse shrinks exactly what was on screen. */
		extern void ayaneo_gb_punch_prerender(const unsigned short *pix);
		ayaneo_gb_punch_prerender((const unsigned short *)GBA_GAME_FREEZE_PA);
	} else {
		extern void ayaneo_gba_punch_prerender(const unsigned short *pix);
		ayaneo_gba_punch_prerender((const unsigned short *)GBA_GAME_FREEZE_PA);
	}
}
/* Show the frozen game full screen as soon as a game ends, from the menu's own plane. The game's
 * last frames were shown through the resizer; once it is let go the panel shows the frame buffers
 * again, which still held the opening transition's last frame (a stale picture of the launch).
 * Both buffers get the frozen frame, so whichever one the panel lands on is right. */
static void reverse_show_now(void)
{
	extern unsigned int g_punch_game_full;
	extern void ayaneo_canvas_to_both(void);
	unsigned int keep = g_punch_game_full, *prev = 0;
	int k;
	ayaneo_menu_audio_silence();   /* the game has stopped: its ring must not loop meanwhile */
	for (k = 0; k < 2; k++) {
		unsigned int cp, cw, ch;
		unsigned int *cv = ayaneo_canvas_back(&cp, &cw, &ch);
		if (cv != prev) {   /* the Konkr's canvas is one buffer, turned into either frame buffer */
			g_punch_game_full = (unsigned int)(uintptr_t)cv;
			reverse_prerender();
			/* into both frame buffers while the game's resizer still holds the panel: the first
			 * present lets it go mid scan onto frame buffer 0 (the Konkr; elsewhere a no-op) */
			if (!prev) ayaneo_canvas_to_both();
			prev = cv;
		}
		ayaneo_canvas_present();
	}
	g_punch_game_full = keep;
}
/* Put the frozen game on the menu's own plane before anything loads: until then the game is shown
 * from its own buffers, which the menu's pack then lands on. Prerenders it, presents it; the
 * closing transition uses that prerender. */
void gba_menu_reverse_hold(void)
{
	extern unsigned int g_punch_game_full;
	extern void ayaneo_canvas_present_from(const unsigned int *src);
	reverse_prerender();
	s_rev_prerendered = 1;
	ayaneo_canvas_present_from((const unsigned int *)(uintptr_t)g_punch_game_full);
}
static void reverse_punch_shrink(void)
{
	if (!s_rev_prerendered) reverse_prerender();
	s_rev_prerendered = 0;
	{
		int i, N = ayaneo_punch_steps();
		/* Start radius = the canvas half diagonal (820 on 1280x960, 577 on 960x640) so the
		 * circle covers the corners on the first frame whatever the panel. */
		int rmax = 0;
		{ unsigned int p0, w0, h0; (void)ayaneo_canvas_back(&p0, &w0, &h0);
		  { unsigned int d2 = (w0 * w0 + h0 * h0) / 4u, r = 1; while (r * r < d2) r++; rmax = (int)r; } }
		for (i = 1; i <= N; i++) {
			extern unsigned int g_punch_game_full;
			extern void ayaneo_canvas_present_from(const unsigned int *src);
			unsigned int p2, w2, h2;
			unsigned int *db = ayaneo_canvas_back(&p2, &w2, &h2);
			int r = rmax * (N - i) / N;                  /* MAX -> 0: game shrinks */
			if (s_rev_dst) { db = s_rev_dst; p2 = w2; }
			extern void ayaneo_punch_compose(uint32_t *dst, const uint32_t *snap, const uint32_t *game_full,
							 int pitch, int W, int H, int radius);
			ayaneo_punch_compose(db, s_rev_snap, (const uint32_t *)(uintptr_t)g_punch_game_full, (int)p2,
					     (int)w2, (int)h2, r);
			if (s_rev_dst) ayaneo_canvas_present_from(s_rev_dst); else ayaneo_canvas_present();
			mtk_wdt_restart();
		}
	}
}

/*
 * Run the SNES-style ROM selector. Returns the chosen ROM index, or -2 if the
 * SNES pack is missing (caller falls back to the plain list).
 */
int gba_snes_menu_run(const gba_rom_entry *roms, int nrom, int start_sel)
{
	const snes_img_entry *cart;
	unsigned int saved_mhz;
	int lang_start;		/* the Language page's selection as the menu opened */
	{ extern void ayaneo_joypad_kpa_reset_toggles(void); ayaneo_joypad_kpa_reset_toggles(); }   /* L2/R2 toggles never carry across sessions */
	{ extern void pico_ra_card(fat_vol *v); pico_ra_card(gba_sd_menu_vol()); }   /* RetroAchievements' account */
	{	/* System > Network: the card, its games (box art) */
		extern void nui_set_roms(fat_vol *vol, const gba_rom_entry *roms, int nrom);
		nui_set_roms(gba_sd_menu_vol(), roms, nrom);
	}
	int do_reverse = g_reverse_punch;	/* consume now so a failed re-entry (pack missing)
						 * cannot leave a stale reverse armed for next time */
	g_reverse_punch = 0;
	if (do_reverse) s_launch_resumes[0] = 0;
	/* Calibrate the analog joypad once here at the carousel (sticks centred / triggers released,
	 * before any game): powers the rail, inits the SGM58031, and samples the rest baseline. */
	{ extern void ayaneo_joypad_calibrate(int force); ayaneo_joypad_calibrate(0); }
	/* Resume on Power On: a ROM suspended with the power key starts straight away, before the
	 * menu paints anything, loads its pack or reads the box art (the core reloads its suspend
	 * state and runs from its first frame; no launch transition). The record is consumed here so
	 * a later power off from the menu boots to the menu. */
	if (!do_reverse) {
		extern int ayaneo_get_resume_on_boot(void);
		extern int ayaneo_resume_take(char *out, int cap);
		char rn[100];
		extern volatile int g_dbg_resume[4];
		g_dbg_resume[3] = ayaneo_get_resume_on_boot();
		if (ayaneo_get_resume_on_boot() && ayaneo_resume_take(rn, sizeof rn)) {
			int k, want;
			g_dbg_resume[1] = 1;
			ayaneo_menu_settings_persist();   /* the cleared record */
			/* the game whose name it is; then one whose name it is in the form before 1.1 */
			for (want = 2; want >= 1; want--)
				for (k = 0; k < nrom; k++)
					if (gba_sd_resume_is(roms[k].name, rn) == want) { g_dbg_resume[2] = k + 1; strcpy(s_launch_resumes, roms[k].name); return k; }
		}
	}
	/* the Current theme is a menu of its own: it runs instead of this one, and hands back here
	 * only when its pack is missing or does not fit the screen */
	{
		extern int g_punch_fade;
		extern unsigned int g_punch_game_full;
		g_punch_fade = 0;   /* this menu opens games through the punch-hole; Current asks for its fade */
		g_punch_game_full = 0x55900000u;   /* and in the default buffers */
		{ extern int g_punch_cached; g_punch_cached = 0; }
		extern int pico_current_run(const gba_rom_entry *roms, int nrom, int start_sel, int do_reverse);
		if (gba_menu_theme() == snes_hash("current")) {
			int r = pico_current_run(roms, nrom, start_sel, do_reverse);
			if (r != -2) return r;
		}
	}
	/* no Classic carousel in this build (snes_menu, snes_scene, snes_render are not built): the
	 * Current pack missing falls back to the driver's plain list */
	(void)cart; (void)saved_mhz; (void)lang_start;
	return -2;
}
