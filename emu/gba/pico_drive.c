/*
 * pico_drive.c - Pico Advance's USB drive (pico_drive.h).
 *
 * The SCSI commands a computer sends a USB stick (Windows, macOS, Linux), each in a Command Block
 * Wrapper and answered with a Command Status Wrapper (USB Mass Storage Bulk-Only Transport 1.0).
 * Nothing stalls: data the computer asked for and the command did not have goes as zeros, and data
 * it sent that the command did not take is read and dropped (both allowed by the BOT spec), so the
 * bulk endpoints never need a halt cleared. A failed command says why in REQUEST SENSE.
 */
#include "pico_drive.h"
#include <string.h>

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v, int big)
{
	int i;
	for (i = 0; i < 4; i++) p[big ? 3 - i : i] = (uint8_t)(v >> (8 * i));
}
static int fail(struct pd *d, uint8_t key, uint8_t asc) { d->key = key; d->asc = asc; return 1; }

/* the computer asked for want bytes: the n at d->buf, then zeros */
static int send(struct pd *d, uint32_t n, uint32_t want)
{
	uint32_t c = want < PD_CHUNK ? want : PD_CHUNK;
	if (n > c) n = c;
	memset(d->buf + n, 0, c - n);
	while (want) {
		if (d->io.in(d->buf, c) < 0) return -1;
		want -= c;
		c = want < PD_CHUNK ? want : PD_CHUNK;
		memset(d->buf, 0, c);
	}
	return 0;
}
/* the computer sends want bytes: read and dropped (a short packet ends it early) */
static int drop(struct pd *d, uint32_t want)
{
	while (want) {
		uint32_t c = want < PD_CHUNK ? want : PD_CHUNK;
		int r = d->io.out(d->buf, c);
		if (r < 0) return -1;
		if ((uint32_t)r < c) break;
		want -= c;
	}
	return 0;
}

/* READ(10), WRITE(10): count blocks at lba, a chunk at a time. 0 done, 1 failed, < 0 the bus */
static int rw(struct pd *d, int write, uint32_t lba, uint32_t count, uint32_t want, int in, uint32_t *left)
{
	int st = 0;
	if (d->ejected) st = fail(d, 0x02, 0x3A);			/* not ready: no medium */
	else if (lba > d->blocks || count > d->blocks - lba) st = fail(d, 0x05, 0x21);	/* out of range */
	else if (count * 512u != want || (want && write == (in != 0))) st = fail(d, 0x05, 0x24);	/* the wrong size or way */
	if (st) {
		*left = want;
		return (in ? send(d, 0, want) : drop(d, want)) < 0 ? -1 : 1;
	}
	while (count) {
		uint32_t n = count < PD_CHUNK / 512u ? count : PD_CHUNK / 512u;
		if (write) {
			int r = d->io.out(d->buf, n * 512u);
			if (r < 0) return -1;
			if ((uint32_t)r != n * 512u) { *left = count * 512u - (uint32_t)r; return fail(d, 0x05, 0x24); }
			if (!st && d->io.wr(lba, n, d->buf) != n) st = fail(d, 0x03, 0x0C);	/* write error */
		} else {
			if (st || d->io.rd(lba, n, d->buf) != n) {	/* unrecovered read error: zeros from here */
				if (!st) st = fail(d, 0x03, 0x11);
				memset(d->buf, 0, n * 512u);
			}
			if (d->io.in(d->buf, n * 512u) < 0) return -1;
		}
		lba += n; count -= n;
	}
	*left = 0;
	return st;
}

int pd_command(struct pd *d, const uint8_t *cbw, int len)
{
	const uint8_t *cb = cbw + 15;
	uint8_t *r = d->buf;
	uint32_t want, n = 0, left = 0;
	int in, st = 0, moved = 0;
	if (len != 31 || le32(cbw) != 0x43425355u) return 1;	/* "USBC" */
	want = le32(cbw + 8);
	in = cbw[12] & 0x80;
	memset(r, 0, 64);
	switch (cb[0]) {
	case 0x00:	/* TEST UNIT READY */
		if (d->ejected) st = fail(d, 0x02, 0x3A);
		break;
	case 0x03:	/* REQUEST SENSE: the last failure, then cleared */
		r[0] = 0x70; r[2] = d->key; r[7] = 10; r[12] = d->asc; n = 18;
		d->key = 0; d->asc = 0;
		break;
	case 0x12:	/* INQUIRY: a removable disk; no vital product data pages */
		if (cb[1] & 1) { st = fail(d, 0x05, 0x24); break; }
		r[1] = 0x80; r[2] = 0x04; r[3] = 0x02; r[4] = 31;
		memcpy(r + 8, "Pico    Advance SD card 1.0 ", 28);	/* vendor 8, product 16, revision 4 */
		n = 36;
		break;
	case 0x1A:	/* MODE SENSE(6): no pages, not write protected */
		r[0] = 3; n = 4;
		break;
	case 0x5A:	/* MODE SENSE(10) */
		r[1] = 6; n = 8;
		break;
	case 0x1B:	/* START STOP UNIT: Eject (LoEj set, Start clear, no power condition) ends the drive;
			 * a plain Stop does not (macOS stops idle disks) */
		if ((cb[4] & 0xF3) == 2) d->ejected = 1;
		break;
	case 0x1E:	/* PREVENT ALLOW MEDIUM REMOVAL */
	case 0x2F:	/* VERIFY(10) */
	case 0x35:	/* SYNCHRONIZE CACHE(10): every write is on the card before its status goes */
		break;
	case 0x23:	/* READ FORMAT CAPACITIES: one formatted capacity, blocks of 512 */
		r[3] = 8; put32(r + 4, d->blocks, 1); r[8] = 2; r[10] = 2; n = 12;
		break;
	case 0x25:	/* READ CAPACITY(10): the last block, the block size */
		put32(r, d->blocks - 1, 1); put32(r + 4, 512, 1); n = 8;
		break;
	case 0x28:	/* READ(10) */
	case 0x2A:	/* WRITE(10) */
		st = rw(d, cb[0] == 0x2A, be32(cb + 2), (uint32_t)cb[7] << 8 | cb[8], want, in, &left);
		if (st < 0) return -1;
		moved = 1;
		break;
	default:	/* invalid command operation code */
		st = fail(d, 0x05, 0x20);
	}
	if (!moved && want) {
		if (in) { if (send(d, n, want) < 0) return -1; left = want > n ? want - n : 0; }
		else { if (drop(d, want) < 0) return -1; left = want; }
	}
	put32(r, 0x53425355u, 0);	/* "USBS", the command's tag, the residue, the status */
	memcpy(r + 4, cbw + 4, 4);
	put32(r + 8, left, 0);
	r[12] = st ? 1 : 0;
	return d->io.in(r, 13) < 0 ? -1 : 0;
}

#ifndef PICO_DRIVE_TEST
/* ==== the console ================================================================================
 * The shelf starts the drive (pico_drive_want, pico_drive_begin): the console's own card access is
 * shut (gba_sd_pc_owns) and the USB interface announced again as mass storage (udc_pico_role). The
 * fastboot thread then serves the commands (pico_drive_serve) until Eject, the bus going quiet (the
 * cable out, Safely Remove, the computer asleep) or B on the console, asked twice (the shelf takes
 * the console off the bus once the computer has read or written nothing for 1 s). The driver then
 * mounts the card again (pico_drive_finish). */
#include <malloc.h>
#include <platform.h>		/* current_time */
#include <kernel/thread.h>
#include <kernel/mutex.h>
#include "sd_fat.h"

extern int usb_read(void *buf, unsigned len), usb_write(void *buf, unsigned len);
extern void fastboot_clear_error(void);
extern int mt_usb_online(void);
extern void udc_pico_role(int storage);
extern volatile unsigned int g_usb_addr_n, g_fb_cmd_n, g_vbus_off_n, g_vbus_off_addr, g_vbus_off_cmd;
extern volatile unsigned int g_dbg_usb_suspends;	/* mt_ssusb.c: the bus went quiet (a SUSPEND) */
extern int card_writer_pending(void) __attribute__((weak));
extern int ayaneo_settings_persist_pending(void);
extern void ayaneo_menu_settings_persist(void);
extern int gba_sd_art_busy(void);	/* gba_driver.c */
extern void mtk_wdt_restart(void);

enum { PD_OFF, PD_ON, PD_DONE };
static struct pd s_pd;
static volatile int s_state, s_role, s_serving, s_busy, s_stop;
static volatile unsigned int s_last, s_cut, s_stop_at;
static mutex_t s_role_mtx;

static unsigned int now_ms(void) { return (unsigned int)current_time(); }
static int writes_pending(void)
{
	return (card_writer_pending && card_writer_pending()) || ayaneo_settings_persist_pending();
}
static int usb_in(void *b, unsigned n) { return usb_write(b, n) < 0 ? -1 : 0; }
static int usb_out(void *b, unsigned n) { return usb_read(b, n); }
/* the card only while the computer has it: a command that outlived the drive does not touch it */
static int ours(void) { return s_state == PD_ON && s_role; }
static unsigned sd_rd(uint32_t lba, uint32_t n, void *b) { mtk_wdt_restart(); return ours() ? gba_sd_bread(lba, n, b) : 0; }
static unsigned sd_wr(uint32_t lba, uint32_t n, const void *b) { mtk_wdt_restart(); return ours() ? gba_sd_bwrite(lba, n, b) : 0; }

/* the interface as mass storage (1) or fastboot (0), s_role_mtx held; the shelf and the fastboot
 * thread may both end the drive, so the second does nothing */
static void role_held(int storage)
{
	if (s_role != storage) { s_role = storage; udc_pico_role(storage); }
}
static void role(int storage)
{
	mutex_acquire(&s_role_mtx);
	role_held(storage);
	mutex_release(&s_role_mtx);
}

/* A computer is there: a host gave the console an address (a charger never does) since the LED
 * thread last saw no cable, 1.5 s ago, and no fastboot command came since then. One drive per plug
 * in: the cable must be seen out before the next. A few counters read: no cost while playing. */
int pico_drive_want(void)
{
	static unsigned int off, addr, cmd, at;
	static int armed;
	unsigned int now = now_ms();
	if (s_state != PD_OFF) return 0;
	if (g_vbus_off_n != off) { off = g_vbus_off_n; addr = g_vbus_off_addr; cmd = g_vbus_off_cmd; armed = 1; at = 0; }
	if (!armed) return 0;
	if (g_fb_cmd_n != cmd) { armed = 0; return 0; }	/* fastboot on this cable: no drive */
	if (g_usb_addr_n != addr) { addr = g_usb_addr_n; at = now ? now : 1u; }
	if (!at || now - at < 1500u) return 0;
	if (gba_sd_art_busy()) return 0;	/* the boot's box art still loading from the card: soon */
	armed = 0;
	return 1;
}

int pico_drive_begin(void)
{
	static int init;
	uint32_t blocks;
	if (!init) { mutex_init(&s_role_mtx); init = 1; }
	if (!s_pd.buf && !(s_pd.buf = memalign(64, PD_CHUNK))) return -1;
	blocks = gba_sd_blocks();
	if (!blocks) return -1;
	{	/* a game's last save and a setting waiting to be written go on the card first; still
		 * waiting after 5 s (a slow card): no drive this time */
		int i;
		for (i = 0; i < 100 && writes_pending(); i++) { mtk_wdt_restart(); thread_sleep(50); }
		if (writes_pending()) return -1;
	}
	gba_sd_give_pc();
	s_pd.io.in = usb_in; s_pd.io.out = usb_out; s_pd.io.rd = sd_rd; s_pd.io.wr = sd_wr;
	s_pd.blocks = blocks; s_pd.key = 0; s_pd.asc = 0; s_pd.ejected = 0;
	s_stop = 0; s_busy = 0; s_last = now_ms();
	s_state = PD_ON;
	role(1);
	return 0;
}

int pico_drive_on(void) { return ours(); }

/* oem diag: the commands read, the last one's code and length, where the serve loop is (1 waits
 * for a command, 2 runs one, 3 ended), the last failed read's count */
volatile unsigned int g_pd_cbw, g_pd_op, g_pd_len, g_pd_where, g_pd_fails;

void pico_drive_serve(const void *first, int len)
{
	static uint8_t cbw[64] __attribute__((aligned(64)));
	unsigned int susp = g_dbg_usb_suspends;
	int n = 0;
	if (first && len == 31) { memcpy(cbw, first, 31); n = 31; }
	s_serving = 1;
	while (ours() && !s_pd.ejected) {
		int op;
		g_pd_where = 1;
		/* 64, as fastboot's commands: mt_ssusb.c completes a short packet (the 31 bytes) only for
		 * a read of 64; a longer read waits for ever */
		if (!n) n = usb_read(cbw, 64);
		if (n < 0) {	/* the bus went */
			unsigned int t0 = now_ms();
			g_pd_fails++;
			fastboot_clear_error();
			n = 0;
			/* B, the cable out, or the computer asleep or done with the drive (Safely Remove: the
			 * bus goes quiet; the console's USB comes back by itself after that, the drive not) */
			if (s_stop || g_dbg_usb_suspends != susp) break;
			thread_sleep(50);
			while (!mt_usb_online() && now_ms() - t0 < 3000u) thread_sleep(50);	/* a bus reset */
			if (!mt_usb_online()) break;
			continue;
		}
		mutex_acquire(&s_role_mtx);	/* B takes the bus away only between commands */
		if (!s_role) { mutex_release(&s_role_mtx); break; }
		s_busy = 1;
		mutex_release(&s_role_mtx);
		op = cbw[15];
		g_pd_cbw++; g_pd_op = (unsigned)op; g_pd_len = (unsigned)n; g_pd_where = 2;
		n = pd_command(&s_pd, cbw, n) < 0 ? -1 : 0;
		if (op == 0x28 || op == 0x2A || op == 0x35) s_last = now_ms();	/* the computer's polls are not use */
		s_busy = 0;
	}
	g_pd_where = 3;
	role(0);
	s_serving = 0;
	if (s_state == PD_ON) s_state = PD_DONE;
}

int pico_drive_tick(int b)
{
	unsigned int now = now_ms();
	if (s_state != PD_ON) return PDS_DONE;
	if (b && !s_stop) { s_stop = 1; s_stop_at = now; }
	if (s_stop && s_role) {	/* the computer quiet a second (10 s at most: it may have hung) */
		mutex_acquire(&s_role_mtx);
		if ((!s_busy && now - s_last >= 1000u) || now - s_stop_at >= 10000u) { s_cut = now ? now : 1u; role_held(0); }
		mutex_release(&s_role_mtx);
	}
	/* off the bus: the fastboot thread ends the drive as its read fails; 3 s at most */
	if (s_stop && !s_role && !s_busy && (!s_serving || now - s_cut > 3000u)) s_state = PD_DONE;
	if (s_state != PD_ON) return PDS_DONE;
	if (s_stop) return PDS_STOPPING;
	return s_serving && mt_usb_online() ? PDS_OPEN : PDS_WAIT;
}

int pico_drive_finish(fat_vol *v)
{
	if (s_state != PD_DONE) return 0;
	gba_sd_take_back(v);		/* the computer may have changed anything: the card read again */
	s_state = PD_OFF;
	ayaneo_menu_settings_persist();	/* a setting changed meanwhile (the volume) written now */
	return 1;
}
#endif
