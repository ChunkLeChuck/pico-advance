/*
 * pico_bt_audio.inc - Bluetooth headphones: the console as an A2DP source (classic Bluetooth, SBC
 * at 48 kHz). Included by pico_bt.inc before its service thread, on which all of this runs
 * (bta_frame from svc_frame, bta_step from svc_step); while it is on, the console to console link
 * is off. The sequences and the reasons: documentation/development/bt-headphones.md.
 *
 *   HCI     classic set-up, inquiry, connection, Secure Simple Pairing (Just Works) or PIN 0000,
 *           the link keys on the card (/gammaos/BTKEYS.DAT)
 *   L2CAP   the signalling channel and basic mode channels (MTU only)
 *   AVDTP   one SBC source end point, as initiator or acceptor
 *   media   RTP packets of SBC frames from the console's 48 kHz ring (ayaneo_audio_take)
 */
#include "pico_sbc.h"
#include "pico_bta.h"
#include "../../../emu/gba/fat_wr.h"

extern int ayaneo_audio_take(short *dst, unsigned max);	/* pico_audio_stream.inc */
extern void ayaneo_audio_bt_quiet(int on);			/* ayaneo_audio.c */
int pico_bt_service_start(void);				/* below in pico_bt.inc */

#define BTA_MTU_IN	672		/* the MTU asked for, L2CAP's default: headphones refused 255
					 * ("unacceptable parameters", 2026-12-08) */
#define BTA_MTU_MAX	1021		/* the most taken in one L2CAP frame (s_l2in): a second ask
					 * may go up to it when they refuse BTA_MTU_IN */
#define BTA_ACL_IN	290		/* the most taken in one ACL packet (Host Buffer Size) */
#define BTA_SEID	1		/* our one stream end point: an SBC source */
#define BTA_PSM_AVDTP	0x0019
#define BTA_BITPOOL	51		/* the most asked for: ~330 kbit/s at 48 kHz, joint stereo */
#define BTA_FRAMES	5		/* SBC frames a packet: 13.3 ms */
#define BTA_TICKS_MS	13000u		/* GPT ticks a millisecond */
#define BTA_IDLE_MS	40u		/* the ring this long unfed: silence sent (a game writes every 17 ms) */

/* ---- what is going on ---- */
static volatile int s_bta_on;		/* the headphones' side is up (the LE link is off) */
enum { BQ_NONE, BQ_ON = PBTA_ON, BQ_OFF = PBTA_OFF, BQ_SCAN = PBTA_SCAN, BQ_PAIR = PBTA_PAIR,
       BQ_CONN = PBTA_CONN, BQ_DROP = PBTA_DROP, BQ_FORGET = PBTA_FORGET };
static volatile int s_bq, s_bq_arg;	/* a request from another thread (bta_ask) */
static volatile int s_bta_own_svc;	/* "on" started the service thread (none ran before) */
static volatile int s_bta_start_failed;	/* the radio did not start for an "on" */
static const char *volatile s_bta_why = "";	/* the last failure, for the Settings page */
static volatile int s_bta_tone;		/* a 1 kHz tone in place of the console's sound */
static int s_bta_auto;			/* on by itself (power on, a lost link): the newest pair
					 * asked for again and again for a minute, then off; any
					 * request from the page clears it */
static unsigned s_bta_auto_tick;	/* that minute's start */
static unsigned s_bta_retry_tick;	/* the last moment a link or a page was up */
#define BTA_AUTO_WAIT_US	60000000u
#define BTA_RETRY_GAP_US	2000000u	/* between pages: they may come by themselves */
static int s_bta_off_at;		/* stopping: the disconnect went out, the thread ends after */
static unsigned s_bta_off_tick;

/* the connection to the headphones */
static unsigned s_acl = 0xffff;		/* its handle, 0xffff none */
static unsigned char s_peer[6];
static int s_conn;			/* 0 none, 1 paging, 2 up (securing), 3 encrypted, 4 dropping */
static int s_we_paged;			/* we opened it (else they did) */
static int s_used_key;			/* a stored key was given: a failure means it is stale */
static unsigned s_conn_tick;
static unsigned s_cred, s_cred_max = 6, s_acl_len = 1021;	/* the controller's ACL buffers */
static unsigned s_cred_tick;		/* the last Number of Completed Packets, or the first buffer taken */
static int s_flushed;			/* a Flush went out for the buffers out since s_cred_tick */

static void cred_take(void)
{
	if (s_cred == s_cred_max) {
		s_cred_tick = gpt4_get_current_tick();
		s_flushed = 0;
	}
	s_cred--;
}
volatile unsigned int g_bta_sent, g_bta_drop;	/* media packets sent, dropped for want of buffers */

/* ---- the HCI command queue: one in flight ---- */
#define BTA_CQ	16
static struct { unsigned short n; unsigned char d[4 + 248]; } s_cq[BTA_CQ];
static unsigned s_cq_head, s_cq_n, s_cmd_op, s_cmd_tick;

static void hci(unsigned op, const void *p, unsigned n)
{
	unsigned char *d;
	if (s_cq_n == BTA_CQ || n > 248) {
		bt_log("bta: hci queue full, %04x lost", op);
		return;
	}
	d = s_cq[(s_cq_head + s_cq_n) % BTA_CQ].d;
	d[0] = 0x01;
	d[1] = (unsigned char)op;
	d[2] = (unsigned char)(op >> 8);
	d[3] = (unsigned char)n;
	if (n) memcpy(d + 4, p, n);
	s_cq[(s_cq_head + s_cq_n) % BTA_CQ].n = (unsigned short)(4 + n);
	s_cq_n++;
}

static void hci_pump(void)
{
	unsigned now = gpt4_get_current_tick();
	if (s_cmd_op && GPT_US(now - s_cmd_tick) < 2000000u)
		return;
	if (s_cmd_op) {
		bt_log("bta: hci %04x not answered", s_cmd_op);
		s_cmd_op = 0;
	}
	if (!s_cq_n)
		return;
	s_cmd_op = (unsigned)(s_cq[s_cq_head].d[1] | s_cq[s_cq_head].d[2] << 8);
	s_cmd_tick = now;
	stp_send(STP_TYPE_BT, s_cq[s_cq_head].d, s_cq[s_cq_head].n);
	s_cq_head = (s_cq_head + 1) % BTA_CQ;
	s_cq_n--;
}

/* a command with an address first and up to 20 bytes after it */
static void hci_addr(unsigned op, const unsigned char *addr, const unsigned char *more, unsigned n)
{
	unsigned char b[26];
	memcpy(b, addr, 6);
	if (n) memcpy(b + 6, more, n);
	hci(op, b, 6 + n);
}

static void hci_handle(unsigned op, unsigned h, int extra)	/* extra < 0: none */
{
	unsigned char b[3] = { (unsigned char)h, (unsigned char)(h >> 8), (unsigned char)extra };
	hci(op, b, extra < 0 ? 2 : 3);
}

/* the link goes: nothing more opens on it, and the Disconnect is sent again after 3 s */
static void bta_drop(void)
{
	if (s_acl == 0xffff)
		return;
	hci_handle(0x0406, s_acl, 0x13);	/* Disconnect, the user ended it */
	s_conn = 4;
	s_conn_tick = gpt4_get_current_tick();
}

/* ---- the headphones found, and those paired ---- */
#define BTA_DEVS	10
struct bta_dev { unsigned char addr[6], psrm, cod[3]; unsigned short clk; signed char rssi; char name[32]; };
static struct bta_dev s_dev[BTA_DEVS];
static int s_ndev, s_inquiry, s_rnr = -1;	/* s_rnr: the device whose name is asked */

#define BTA_KEYS	4
#define BTA_KEYS_MAGIC	0x314b5442u		/* "BTK1" */
struct bta_key { unsigned char addr[6], key[16], type, rsv; char name[32]; };
static struct { unsigned int magic, n; struct bta_key k[BTA_KEYS]; } s_keys;

static void keys_load(void)
{
	fat_vol *v = gba_sd_menu_vol();
	fat_file f;
	memset(&s_keys, 0, sizeof s_keys);
	if (v && fat_open(v, "/gammaos/BTKEYS.DAT", &f) == 0 && f.size == sizeof s_keys &&
	    fat_read(&f, 0, &s_keys, sizeof s_keys) == sizeof s_keys &&
	    s_keys.magic == BTA_KEYS_MAGIC && s_keys.n <= BTA_KEYS)
		return;
	memset(&s_keys, 0, sizeof s_keys);
	s_keys.magic = BTA_KEYS_MAGIC;
}

static void keys_save(void)
{
	fat_vol *v = gba_sd_menu_vol();
	int rc = v ? fat_wr_put(v, "/gammaos", "BTKEYS.DAT", &s_keys, sizeof s_keys) : -100;
	if (rc) bt_log("bta: keys not saved (%d)", rc);
}

static int key_find(const unsigned char *addr)
{
	unsigned i;
	for (i = 0; i < s_keys.n; i++)
		if (!memcmp(s_keys.k[i].addr, addr, 6))
			return (int)i;
	return -1;
}

static void key_forget(int i)
{
	if (i < 0 || (unsigned)i >= s_keys.n)
		return;
	memmove(&s_keys.k[i], &s_keys.k[i + 1], (s_keys.n - (unsigned)i - 1) * sizeof s_keys.k[0]);
	s_keys.n--;
	keys_save();
}

/* a new key: the newest first, four kept */
static void key_store(const unsigned char *addr, const unsigned char *key, unsigned type)
{
	struct bta_key k;
	int i;
	memset(&k, 0, sizeof k);
	memcpy(k.addr, addr, 6);
	memcpy(k.key, key, 16);
	k.type = (unsigned char)type;
	for (i = 0; i < s_ndev; i++)
		if (!memcmp(s_dev[i].addr, addr, 6))
			memcpy(k.name, s_dev[i].name, sizeof k.name);
	if ((i = key_find(addr)) >= 0) {
		if (!k.name[0]) memcpy(k.name, s_keys.k[i].name, sizeof k.name);
		memmove(&s_keys.k[i], &s_keys.k[i + 1], (s_keys.n - (unsigned)i - 1) * sizeof k);
		s_keys.n--;
	}
	if (s_keys.n == BTA_KEYS)
		s_keys.n--;
	memmove(&s_keys.k[1], &s_keys.k[0], s_keys.n * sizeof k);
	s_keys.k[0] = k;
	s_keys.n++;
	keys_save();
}

static void dev_note(const unsigned char *addr, unsigned psrm, const unsigned char *cod, unsigned clk,
		     int rssi, const unsigned char *name, unsigned nlen)
{
	int i;
	for (i = 0; i < s_ndev && memcmp(s_dev[i].addr, addr, 6); i++)
		;
	if (i == s_ndev) {
		if (s_ndev == BTA_DEVS)
			return;
		memset(&s_dev[i], 0, sizeof s_dev[i]);
		s_ndev++;
	}
	memcpy(s_dev[i].addr, addr, 6);
	s_dev[i].psrm = (unsigned char)psrm;
	memcpy(s_dev[i].cod, cod, 3);
	s_dev[i].clk = (unsigned short)clk;
	s_dev[i].rssi = (signed char)rssi;
	if (name && nlen) {
		if (nlen > sizeof s_dev[i].name - 1) nlen = sizeof s_dev[i].name - 1;
		memcpy(s_dev[i].name, name, nlen);
		s_dev[i].name[nlen] = 0;
	}
}

/* the name in an extended inquiry response */
static void eir_name(const unsigned char *e, unsigned n, const unsigned char **name, unsigned *nlen)
{
	unsigned k = 0;
	*name = 0;
	*nlen = 0;
	while (k + 1 < n && e[k]) {
		unsigned l = e[k], t = e[k + 1];
		if (k + 1 + l > n) break;
		if ((t == 0x09 || (t == 0x08 && !*name)) && l > 1) {
			*name = e + k + 2;
			*nlen = l - 1;
		}
		k += 1 + l;
	}
}

static void rnr_next(void)
{
	int i;
	for (i = s_rnr + 1; i < s_ndev && s_dev[i].name[0]; i++)
		;
	s_rnr = i < s_ndev ? i : -1;
	if (s_rnr >= 0) {
		unsigned char m[4] = { s_dev[i].psrm, 0, (unsigned char)s_dev[i].clk,
				       (unsigned char)((s_dev[i].clk >> 8) | 0x80) };
		hci_addr(0x0419, s_dev[i].addr, m, 4);		/* Remote Name Request */
	}
}

/* ---- this console's address: from its serial, as the LE one (bt_le_identity) ---- */
static void bta_set_addr(void)
{
	unsigned long long h = 0x84222325cbf29ce4ull;	/* FNV-1a, another start than the LE one */
	unsigned char a[6];
	const char *p;
	unsigned i;
	for (p = sn_buf; *p; p++) {
		h ^= (unsigned char)*p;
		h *= 0x100000001b3ull;
	}
	for (i = 0; i < 6; i++)
		a[i] = (unsigned char)(h >> (8 * i));
	a[5] = (unsigned char)((a[5] & 0xfc) | 0x02);	/* locally administered, unicast */
	if (a[2] == 0x9e && a[1] == 0x8b && a[0] < 0x40)
		a[0] |= 0x40;				/* not an inquiry access code */
	hci(0xfc1a, a, 6);
	hci(0x1009, 0, 0);				/* Read BD_ADDR: into the log */
}

/* ---- L2CAP ---- */
struct l2ch { unsigned short lcid, rcid, rmtu; unsigned char st, cfg, ours, again; };	/* st: 0 free, 1 asked, 2 configuring, 3 open; cfg: 1 ours taken, 2 theirs answered; again: our configuration asked a second time */
static struct l2ch s_ch[2] = { { 0x0040, 0, 672, 0, 0, 0 }, { 0x0041, 0, 672, 0, 0, 0 } };	/* 0 AVDTP signalling, 1 media */
static unsigned char s_l2id;
static unsigned char s_l2in[4 + BTA_MTU_MAX];
static unsigned s_l2have, s_l2want;
static unsigned s_l2_tick;		/* a channel last asked for or configured: set-ups get 5 s */

static void av_channel_open(int i);
static void av_reset(void);
static void av_fail(const char *why);

static unsigned l2_next_id(void)
{
	s_l2id = (unsigned char)(s_l2id % 255u + 1u);
	return s_l2id;
}

/* one L2CAP frame to the headphones (fits one ACL packet) */
static void l2_send(unsigned cid, const unsigned char *p, unsigned n)
{
	static unsigned char f[9 + 64];
	if (s_acl == 0xffff || n > sizeof f - 9)
		return;
	f[0] = 0x02;
	f[1] = (unsigned char)s_acl;
	f[2] = (unsigned char)(((s_acl >> 8) & 0x0f) | 0x20);	/* first, automatically flushable */
	f[3] = (unsigned char)(n + 4);
	f[4] = (unsigned char)((n + 4) >> 8);
	f[5] = (unsigned char)n;
	f[6] = (unsigned char)(n >> 8);
	f[7] = (unsigned char)cid;
	f[8] = (unsigned char)(cid >> 8);
	memcpy(f + 9, p, n);
	if (!s_cred) {				/* the controller has no buffer: never more than it gave */
		bt_log("bta: no buffer, signal on %04x lost", cid);
		return;
	}
	if (stp_send(STP_TYPE_BT, f, 9 + n) == 0)
		cred_take();
}

static void l2_sig(unsigned code, unsigned id, const unsigned char *d, unsigned n)
{
	unsigned char b[48];
	b[0] = (unsigned char)code;
	b[1] = (unsigned char)id;
	b[2] = (unsigned char)n;
	b[3] = 0;
	memcpy(b + 4, d, n);
	l2_send(0x0001, b, 4 + n);
}

/* our configuration of channel i: the MTU we take in (BTA_MTU_IN, or what they asked for) */
static void l2_config(int i, unsigned mtu)
{
	unsigned char d[8] = { (unsigned char)s_ch[i].rcid, (unsigned char)(s_ch[i].rcid >> 8), 0, 0,
			       0x01, 0x02, (unsigned char)mtu, (unsigned char)(mtu >> 8) };
	s_ch[i].st = 2;
	s_ch[i].again = mtu != BTA_MTU_IN;
	s_l2_tick = gpt4_get_current_tick();
	l2_sig(0x04, l2_next_id(), d, sizeof d);
}

/* we open channel i (AVDTP's PSM: the signalling channel first, the media channel second) */
static void l2_open(int i)
{
	unsigned char d[4] = { BTA_PSM_AVDTP & 0xff, BTA_PSM_AVDTP >> 8, (unsigned char)s_ch[i].lcid,
			       (unsigned char)(s_ch[i].lcid >> 8) };
	s_ch[i].st = 1;
	s_ch[i].cfg = 0;
	s_ch[i].rcid = 0;
	s_ch[i].rmtu = 672;
	s_ch[i].ours = 1;
	s_l2_tick = gpt4_get_current_tick();
	l2_sig(0x02, l2_next_id(), d, 4);
}

static void l2_close(int i)
{
	if (s_ch[i].st >= 2) {
		unsigned char d[4] = { (unsigned char)s_ch[i].rcid, (unsigned char)(s_ch[i].rcid >> 8),
				       (unsigned char)s_ch[i].lcid, (unsigned char)(s_ch[i].lcid >> 8) };
		l2_sig(0x06, l2_next_id(), d, 4);
	}
	s_ch[i].st = 0;
}

static void l2_check_open(int i)
{
	if (s_ch[i].st == 2 && s_ch[i].cfg == 3) {
		s_ch[i].st = 3;
		bt_log("bta: %s channel open, mtu %u", i ? "media" : "signalling", s_ch[i].rmtu);
		av_channel_open(i);
	}
}

static int l2_by_lcid(unsigned cid)
{
	return cid == s_ch[0].lcid ? 0 : cid == s_ch[1].lcid ? 1 : -1;
}

static void l2_signal(const unsigned char *p, unsigned n)
{
	while (n >= 4) {
		unsigned code = p[0], id = p[1], len = (unsigned)(p[2] | p[3] << 8);
		const unsigned char *d = p + 4;
		int i;
		if (4 + len > n)
			break;
		switch (code) {
		case 0x02: {			/* Connection Request: PSM, their CID */
			unsigned psm = len >= 4 ? (unsigned)(d[0] | d[1] << 8) : 0;
			unsigned scid = len >= 4 ? (unsigned)(d[2] | d[3] << 8) : 0;
			unsigned char r[8] = { 0, 0, (unsigned char)scid, (unsigned char)(scid >> 8), 0x02, 0, 0, 0 };
			i = psm != BTA_PSM_AVDTP || s_conn == 4 ? -1 :	/* not while the link goes */
			    s_ch[0].st == 0 ? 0 : s_ch[0].st == 3 && s_ch[1].st == 0 ? 1 : -1;
			if (i < 0) {
				if (psm == BTA_PSM_AVDTP) r[4] = 0x04;	/* no resources */
				l2_sig(0x03, id, r, 8);			/* else: PSM not supported */
				break;
			}
			s_ch[i].rcid = (unsigned short)scid;
			s_ch[i].rmtu = 672;
			s_ch[i].cfg = 0;
			s_ch[i].ours = 0;
			s_ch[i].st = 2;
			r[0] = (unsigned char)s_ch[i].lcid;
			r[1] = (unsigned char)(s_ch[i].lcid >> 8);
			r[4] = 0;
			l2_sig(0x03, id, r, 8);
			l2_config(i, BTA_MTU_IN);
			break;
		}
		case 0x03: {			/* Connection Response: their CID, ours, result */
			unsigned result = len >= 6 ? (unsigned)(d[4] | d[5] << 8) : 0xffff;
			i = len >= 4 ? l2_by_lcid((unsigned)(d[2] | d[3] << 8)) : -1;
			if (i < 0 || s_ch[i].st != 1 || result == 1)	/* 1: pending, the answer follows */
				break;
			if (result) {
				bt_log("bta: channel refused (%u)", result);
				s_ch[i].st = 0;
				av_fail("no audio channel");
				break;
			}
			s_ch[i].rcid = (unsigned short)(d[0] | d[1] << 8);
			l2_config(i, BTA_MTU_IN);
			break;
		}
		case 0x04: {			/* Configuration Request: our CID, flags, options */
			unsigned k;
			unsigned char r[6] = { 0, 0, 0, 0, 0, 0 };
			i = len >= 4 ? l2_by_lcid((unsigned)(d[0] | d[1] << 8)) : -1;
			if (i < 0 || s_ch[i].st != 2) {
				unsigned char rj[6] = { 0x02, 0, d[0], d[1], 0, 0 };	/* invalid CID */
				l2_sig(0x01, id, rj, len >= 2 ? 6 : 2);
				break;
			}
			for (k = 4; k + 2 <= len && k + 2 + d[k + 1] <= len; k += 2u + d[k + 1])
				if ((d[k] & 0x7f) == 0x01 && d[k + 1] == 2)
					s_ch[i].rmtu = (unsigned short)(d[k + 2] | d[k + 3] << 8);
			r[0] = (unsigned char)s_ch[i].rcid;
			r[1] = (unsigned char)(s_ch[i].rcid >> 8);
			l2_sig(0x05, id, r, 6);
			s_ch[i].cfg |= 2;
			l2_check_open(i);
			break;
		}
		case 0x05:			/* Configuration Response: our CID, flags, result */
			i = len >= 6 ? l2_by_lcid((unsigned)(d[0] | d[1] << 8)) : -1;
			if (i < 0 || s_ch[i].st != 2)
				break;
			if ((d[4] | d[5] << 8) == 4)	/* pending: the answer follows */
				break;
			if (d[4] | d[5]) {	/* the options they would take follow: their first 8 bytes */
				unsigned k, want = 0;
				bt_log("bta: configuration refused (%u) %02x %02x %02x %02x %02x %02x %02x %02x",
				       (unsigned)(d[4] | d[5] << 8), len > 6 ? d[6] : 0, len > 7 ? d[7] : 0,
				       len > 8 ? d[8] : 0, len > 9 ? d[9] : 0, len > 10 ? d[10] : 0,
				       len > 11 ? d[11] : 0, len > 12 ? d[12] : 0, len > 13 ? d[13] : 0);
				for (k = 6; k + 2 <= len && k + 2 + d[k + 1] <= len; k += 2u + d[k + 1])
					if ((d[k] & 0x7f) == 0x01 && d[k + 1] == 2)
						want = (unsigned)(d[k + 2] | d[k + 3] << 8);
				if ((d[4] | d[5] << 8) == 1 && !s_ch[i].again && want > BTA_MTU_IN && want <= BTA_MTU_MAX) {
					l2_config(i, want);	/* once more, with the MTU they named */
					break;
				}
				av_fail("channel not configured");
				break;
			}
			s_ch[i].cfg |= 1;
			l2_check_open(i);
			break;
		case 0x06: {			/* Disconnection Request: our CID, theirs */
			i = len >= 4 ? l2_by_lcid((unsigned)(d[0] | d[1] << 8)) : -1;
			if (len >= 4)
				l2_sig(0x07, id, d, 4);
			if (i == 0) {
				s_ch[1].st = 0;
				av_reset();
			} else if (i == 1) {
				av_reset();		/* the stream's channel gone: start again from idle */
			}
			if (i >= 0) s_ch[i].st = 0;
			break;
		}
		case 0x08:			/* Echo Request */
			l2_sig(0x09, id, 0, 0);
			break;
		case 0x0a: {			/* Information Request */
			unsigned t = len >= 2 ? (unsigned)(d[0] | d[1] << 8) : 0;
			unsigned char r[12] = { (unsigned char)t, (unsigned char)(t >> 8), 0, 0 };
			if (t == 2)			/* extended features: none */
				l2_sig(0x0b, id, r, 8);
			else if (t == 3) {		/* fixed channels: signalling */
				r[4] = 0x02;
				l2_sig(0x0b, id, r, 12);
			} else {
				r[2] = 1;		/* not supported */
				l2_sig(0x0b, id, r, 4);
			}
			break;
		}
		case 0x01: case 0x07: case 0x09: case 0x0b:
			break;
		default: {
			unsigned char rj[2] = { 0, 0 };	/* not understood */
			l2_sig(0x01, id, rj, 2);
			break;
		}
		}
		p += 4 + len;
		n -= 4 + len;
	}
}

/* ---- AVDTP ---- */
enum { AV_IDLE, AV_DISCOVER, AV_GETCAP, AV_SETCONF, AV_CONFIGURED, AV_OPENING, AV_OPEN, AV_STARTING, AV_STREAMING };
static int s_av;
static unsigned char s_av_label, s_av_wait, s_av_rseid, s_av_cand[8], s_av_ncand, s_av_ci;
static unsigned char s_av_cfg[4];	/* rate and mode, blocks + subbands + allocation, min, max bitpool */
static unsigned s_av_tick;
static int s_av_seen;			/* an AVDTP command went either way on this signalling channel */
static void bta_stream(int on);

static void av_send(unsigned b0, unsigned sig, const unsigned char *d, unsigned n)
{
	unsigned char b[16];
	if (s_ch[0].st != 3 || n > sizeof b - 2)
		return;
	b[0] = (unsigned char)b0;
	b[1] = (unsigned char)sig;
	if (n) memcpy(b + 2, d, n);
	l2_send(s_ch[0].rcid, b, 2 + n);
}

static void av_cmd(unsigned sig, const unsigned char *d, unsigned n)
{
	s_av_label = (unsigned char)((s_av_label + 1) & 15);
	s_av_wait = (unsigned char)sig;
	s_av_tick = gpt4_get_current_tick();
	av_send((unsigned)s_av_label << 4, sig, d, n);
}

static void av_seid_cmd(unsigned sig)
{
	unsigned char d = (unsigned char)(s_av_rseid << 2);
	av_cmd(sig, &d, 1);
}

static void av_reset(void)
{
	bta_stream(0);
	s_av = AV_IDLE;
	s_av_wait = 0;
}

/* the SBC capabilities in a list of service capabilities: 1 found */
static int av_sbc(const unsigned char *d, unsigned n, unsigned char cap[4])
{
	unsigned k = 0;
	while (k + 2 <= n) {
		unsigned cat = d[k], l = d[k + 1];
		if (k + 2 + l > n)
			break;
		if (cat == 7 && l >= 6 && (d[k + 2] >> 4) == 0 && d[k + 3] == 0) {
			memcpy(cap, d + k + 4, 4);
			return 1;
		}
		k += 2 + l;
	}
	return 0;
}

/* what the encoder does: 48 kHz, joint stereo, 16 blocks, 8 subbands, loudness */
static int av_fits(const unsigned char c[4])
{
	return (c[0] & 0x10) && (c[0] & 0x01) && (c[1] & 0x10) && (c[1] & 0x04) && (c[1] & 0x01) &&
	       c[2] <= c[3] && c[3] >= 2;
}

static void av_fail(const char *why)
{
	bt_log("bta: %s", why);
	s_bta_why = why;
	av_reset();
	s_ch[0].st = s_ch[1].st = 0;		/* the link goes: once is enough */
	bta_drop();
}

/* our command answered */
static void av_answer(unsigned sig, int ok, const unsigned char *d, unsigned n)
{
	static const unsigned char step[8] = { [0x01] = AV_DISCOVER, [0x02] = AV_GETCAP, [0x03] = AV_SETCONF,
					       [0x06] = AV_OPENING, [0x07] = AV_STARTING };
	unsigned char cap[4];
	unsigned k;
	if (sig >= sizeof step || !step[sig] || s_av != step[sig])
		return;				/* their own commands moved the state on meanwhile */
	switch (sig) {
	case 0x01:				/* DISCOVER: the free audio sinks */
		s_av_ncand = 0;
		for (k = 0; ok && k + 1 < n && s_av_ncand < sizeof s_av_cand; k += 2)
			if (!(d[k] & 2) && (d[k + 1] >> 4) == 0 && (d[k + 1] & 8))
				s_av_cand[s_av_ncand++] = (unsigned char)(d[k] >> 2);
		if (!s_av_ncand) {
			av_fail("no free audio sink");
			break;
		}
		s_av_ci = 0;
		s_av = AV_GETCAP;
		s_av_rseid = s_av_cand[0];
		av_seid_cmd(0x02);
		break;
	case 0x02:				/* GET_CAPABILITIES: SBC there? */
		if (ok && av_sbc(d, n, cap) && av_fits(cap)) {
			unsigned char sc[12] = { (unsigned char)(s_av_rseid << 2), BTA_SEID << 2, 0x01, 0x00,
						 0x07, 0x06, 0x00, 0x00 };
			s_av_cfg[0] = 0x10 | 0x01;
			s_av_cfg[1] = 0x10 | 0x04 | 0x01;
			s_av_cfg[2] = cap[2] < 2 ? 2 : cap[2];
			s_av_cfg[3] = cap[3] < BTA_BITPOOL ? cap[3] : BTA_BITPOOL;
			if (s_av_cfg[3] < s_av_cfg[2])
				s_av_cfg[3] = s_av_cfg[2];
			memcpy(sc + 8, s_av_cfg, 4);
			s_av = AV_SETCONF;
			av_cmd(0x03, sc, sizeof sc);
			break;
		}
		if (++s_av_ci < s_av_ncand) {
			s_av_rseid = s_av_cand[s_av_ci];
			av_seid_cmd(0x02);
		} else {
			av_fail("no sink takes SBC 48 kHz joint stereo");
		}
		break;
	case 0x03:				/* SET_CONFIGURATION */
		if (!ok) { av_fail("configuration refused"); break; }
		s_av = AV_OPENING;
		av_seid_cmd(0x06);
		break;
	case 0x06:				/* OPEN: then the media channel */
		if (!ok) { av_fail("open refused"); break; }
		s_av = AV_OPEN;
		if (s_ch[1].st == 0)
			l2_open(1);
		break;
	case 0x07:				/* START (refused: they may have started it themselves) */
		if (ok) bta_stream(1);
		else bt_log("bta: start refused");
		break;
	}
}

/* their command: we answer as the acceptor */
static void av_command(unsigned label, unsigned sig, const unsigned char *d, unsigned n)
{
	static const unsigned char caps[10] = { 0x01, 0x00, 0x07, 0x06, 0x00, 0x00, 0x10 | 0x01,
						0x10 | 0x04 | 0x01, 2, 53 };
	unsigned char r[12];
	unsigned acc = label << 4 | 2, rej = label << 4 | 3;
	switch (sig) {
	case 0x01:				/* DISCOVER: our one source */
		r[0] = (unsigned char)(BTA_SEID << 2 | (s_av >= AV_CONFIGURED ? 2 : 0));
		r[1] = 0x00;			/* audio, source */
		av_send(acc, sig, r, 2);
		break;
	case 0x02: case 0x0c:			/* GET_(ALL_)CAPABILITIES */
		av_send(acc, sig, caps, sizeof caps);
		break;
	case 0x03: {				/* SET_CONFIGURATION: our SEID, theirs, capabilities */
		unsigned char cap[4];
		if (s_av >= AV_CONFIGURED) {
			r[0] = 0x00; r[1] = 0x13;	/* in use */
			av_send(rej, sig, r, 2);
			break;
		}
		if (n < 2 || !av_sbc(d + 2, n - 2, cap) || cap[0] != (0x10 | 0x01) ||
		    cap[1] != (0x10 | 0x04 | 0x01) || cap[2] < 2 || cap[3] < cap[2] || cap[3] > 53) {
			r[0] = 0x07; r[1] = 0x29;	/* unsupported configuration */
			av_send(rej, sig, r, 2);
			break;
		}
		memcpy(s_av_cfg, cap, 4);
		s_av_rseid = (unsigned char)(d[1] >> 2);
		s_av = AV_CONFIGURED;
		s_av_wait = 0;			/* they lead: our own set-up stops here */
		av_send(acc, sig, 0, 0);
		break;
	}
	case 0x04:				/* GET_CONFIGURATION */
		memcpy(r, caps, 6);
		memcpy(r + 6, s_av_cfg, 4);
		av_send(acc, sig, r, 10);
		break;
	case 0x06:				/* OPEN: they open the media channel next */
		if (s_av != AV_CONFIGURED) {
			r[0] = 0x31;		/* bad state */
			av_send(rej, sig, r, 1);
			break;
		}
		s_av = AV_OPEN;
		av_send(acc, sig, 0, 0);
		break;
	case 0x07:				/* START: now, or once the media channel opens */
		if (s_av < AV_OPEN) {
			r[0] = (unsigned char)(BTA_SEID << 2);
			r[1] = 0x31;		/* bad state */
			av_send(rej, sig, r, 2);
			break;
		}
		av_send(acc, sig, 0, 0);
		if (s_ch[1].st == 3)
			bta_stream(1);
		else
			s_av = AV_STARTING;
		break;
	case 0x09:				/* SUSPEND */
		av_send(acc, sig, 0, 0);
		bta_stream(0);
		if (s_av == AV_STREAMING) s_av = AV_OPEN;
		break;
	case 0x08: case 0x0a:			/* CLOSE, ABORT */
		av_send(acc, sig, 0, 0);
		av_reset();
		break;
	case 0x0d:				/* DELAY_REPORT: in 1/10 ms */
		if (n >= 3) bt_log("bta: headphones' delay %u.%u ms", (unsigned)(d[1] << 8 | d[2]) / 10u,
				   (unsigned)(d[1] << 8 | d[2]) % 10u);
		av_send(acc, sig, 0, 0);
		break;
	default:				/* general reject */
		av_send(label << 4 | 1, sig, 0, 0);
		break;
	}
}

static void av_msg(const unsigned char *p, unsigned n)
{
	unsigned label, mt, sig;
	if (n < 2 || ((p[0] >> 2) & 3) != 0)	/* fragmented messages: not used */
		return;
	label = p[0] >> 4;
	mt = p[0] & 3;
	sig = p[1] & 0x3f;
	if (mt == 0) {
		s_av_seen = 1;
		av_command(label, sig, p + 2, n - 2);
	}
	else if (sig == s_av_wait && label == s_av_label) {
		s_av_wait = 0;
		av_answer(sig, mt == 2, p + 2, n - 2);
	}
}

/* a channel just opened */
static void av_channel_open(int i)
{
	if (i == 0) {
		s_av_seen = s_ch[0].ours;
		s_av_tick = gpt4_get_current_tick();
		if (s_ch[0].ours) {		/* we lead: find their sink */
			s_av = AV_DISCOVER;
			av_cmd(0x01, 0, 0);
		}
	}
	if (i == 1 && s_av == AV_STARTING)	/* they started before the channel was there */
		bta_stream(1);
	else if (i == 1 && s_av == AV_OPEN) {	/* the media channel: we start */
		s_av = AV_STARTING;
		av_seid_cmd(0x07);
	}
}

/* ---- the stream ---- */
static struct pico_sbc s_sbc;
static short s_pcm[SBC_FRAME_SAMPLES * 2];
static unsigned s_pcm_n, s_nf, s_nf_max, s_fl, s_pace_tick, s_tone_ph;
static unsigned s_data_tick;		/* the last sound taken from the ring */
static int s_idle;			/* the ring unfed: paced silence in its place */
static unsigned short s_seq;
static unsigned s_ts;
static unsigned char s_mp[9 + 13 + 15 * 120];	/* H4, ACL and L2CAP headers, RTP, SBC header, frames */
static const short s_tone[48] = {
	0, 1044, 2071, 3061, 4000, 4870, 5657, 6347, 6928, 7391, 7727, 7932, 8000, 7932, 7727, 7391,
	6928, 6347, 5657, 4870, 4000, 3061, 2071, 1044, 0, -1044, -2071, -3061, -4000, -4870, -5657,
	-6347, -6928, -7391, -7727, -7932, -8000, -7932, -7727, -7391, -6928, -6347, -5657, -4870,
	-4000, -3061, -2071, -1044,
};

static void bta_stream(int on)
{
	if (on && s_av != AV_STREAMING) {
		pico_sbc_init(&s_sbc, SBC_FREQ_48K, s_av_cfg[3]);
		s_fl = pico_sbc_frame_len(&s_sbc);
		s_nf_max = BTA_FRAMES;
		while (s_nf_max > 1 && (13 + s_nf_max * s_fl > s_ch[1].rmtu || 4 + 13 + s_nf_max * s_fl > s_acl_len))
			s_nf_max--;
		s_pcm_n = s_nf = 0;
		s_pace_tick = s_data_tick = gpt4_get_current_tick();
		s_idle = 0;
		ayaneo_audio_take(0, 0);		/* the ring from now on */
		ayaneo_audio_bt_quiet(1);
		s_av = AV_STREAMING;
		bt_log("bta: streaming, bitpool %u, %u frames of %u bytes a packet", s_av_cfg[3], s_nf_max, s_fl);
	} else if (!on && s_av == AV_STREAMING) {
		ayaneo_audio_bt_quiet(0);
		s_av = AV_OPEN;
		bt_log("bta: stream stopped, %u packets sent, %u dropped", g_bta_sent, g_bta_drop);
	}
}

static void media_send(void)
{
	unsigned n = 13 + s_nf * s_fl;
	if (s_cred > 2) {
		unsigned char *f = s_mp;
		unsigned cid = s_ch[1].rcid;
		f[0] = 0x02;
		f[1] = (unsigned char)s_acl;
		f[2] = (unsigned char)(((s_acl >> 8) & 0x0f) | 0x20);
		f[3] = (unsigned char)(n + 4);
		f[4] = (unsigned char)((n + 4) >> 8);
		f[5] = (unsigned char)n;
		f[6] = (unsigned char)(n >> 8);
		f[7] = (unsigned char)cid;
		f[8] = (unsigned char)(cid >> 8);
		f[9] = 0x80;				/* RTP 2 */
		f[10] = 0x60;				/* payload type 96 */
		f[11] = (unsigned char)(s_seq >> 8);
		f[12] = (unsigned char)s_seq;
		f[13] = (unsigned char)(s_ts >> 24);
		f[14] = (unsigned char)(s_ts >> 16);
		f[15] = (unsigned char)(s_ts >> 8);
		f[16] = (unsigned char)s_ts;
		f[17] = f[18] = f[19] = 0;		/* SSRC 1 */
		f[20] = 1;
		f[21] = (unsigned char)s_nf;		/* SBC: the frame count */
		if (stp_send(STP_TYPE_BT, f, 9 + n) == 0) {
			cred_take();
			g_bta_sent++;
		}
	} else {
		g_bta_drop++;
	}
	s_seq++;				/* a gap tells the headphones one was lost */
	s_ts += s_nf * SBC_FRAME_SAMPLES;
	s_nf = 0;
}

/* the pace clock on by n frames (the remainder kept: 13000 / 48 is not whole) */
static unsigned s_pace_rem;
static void pace_add(unsigned n)
{
	unsigned t = n * BTA_TICKS_MS + s_pace_rem;
	s_pace_tick += t / 48u;
	s_pace_rem = t % 48u;
}

/* stereo frames of silence or tone due by the 13 MHz timer, up to max */
static unsigned paced(short *dst, unsigned max)
{
	unsigned now = gpt4_get_current_tick(), due, i;
	int lag = (int)(now - s_pace_tick);
	if (lag < 0)				/* the sound sent runs on past now */
		return 0;
	if (lag > (int)(100u * BTA_TICKS_MS)) {	/* a long wait (a stall): not made up for */
		s_pace_tick = now;
		return 0;
	}
	due = (unsigned)lag * 48u / BTA_TICKS_MS;
	if (due > max)
		due = max;
	for (i = 0; i < due; i++) {
		short v = s_bta_tone ? s_tone[s_tone_ph] : 0;
		s_tone_ph = (s_tone_ph + 1) % 48u;
		dst[2 * i] = dst[2 * i + 1] = v;
	}
	pace_add(due);
	return due;
}

static void media_pump(void)
{
	for (;;) {
		unsigned want = SBC_FRAME_SAMPLES - s_pcm_n;
		int got = s_bta_tone ? -1 : ayaneo_audio_take(s_pcm + s_pcm_n * 2, want);
		/* nothing new for BTA_IDLE_MS (the shelf between two cart sounds): silence, as the
		 * speaker plays. Headphones fed nothing let their buffer run dry, and a short sound
		 * after that gap is lost while they start again. s_pace_tick counts the sound sent
		 * (kept within 40 ms behind and 50 ms ahead of now), so the silence makes up the wait
		 * and any time a sound's start or end missed: the headphones get real time */
		unsigned now = gpt4_get_current_tick();
		if (got > 0) {
			pace_add((unsigned)got);
			if ((int)(now - s_pace_tick) > (int)(40u * BTA_TICKS_MS))
				s_pace_tick = now - 40u * BTA_TICKS_MS;	/* + the idle wait: under paced()'s 100 ms */
			if ((int)(s_pace_tick - now) > (int)(50u * BTA_TICKS_MS))
				s_pace_tick = now + 50u * BTA_TICKS_MS;
			s_data_tick = now;
			s_idle = 0;
		} else if (got < 0 || s_idle || now - s_data_tick > BTA_IDLE_MS * BTA_TICKS_MS) {
			s_idle = 1;			/* until the ring has new sound */
			got = (int)paced(s_pcm + s_pcm_n * 2, want);
		}
		s_pcm_n += (unsigned)got;
		if (s_pcm_n < SBC_FRAME_SAMPLES)
			return;
		pico_sbc_encode(&s_sbc, s_pcm, s_mp + 22 + s_nf * s_fl);
		s_pcm_n = 0;
		if (++s_nf == s_nf_max)
			media_send();
	}
}

/* ---- the controller's events and the headphones' data ---- */
static void bta_disconnected(void)
{
	bta_stream(0);
	s_acl = 0xffff;
	s_conn = 0;
	s_ch[0].st = s_ch[1].st = 0;
	s_l2want = 0;
	av_reset();
}

static void bta_event(const unsigned char *p, unsigned code, unsigned n)
{
	unsigned i;
	switch (code) {
	case 0x0e: {				/* Command Complete */
		unsigned op = n >= 3 ? (unsigned)(p[1] | p[2] << 8) : 0, st = n >= 4 ? p[3] : 0;
		if (op == s_cmd_op) s_cmd_op = 0;
		if (op == 0x1005 && !st && n >= 9) {	/* Read Buffer Size */
			s_acl_len = (unsigned)(p[4] | p[5] << 8);
			s_cred = s_cred_max = (unsigned)(p[7] | p[8] << 8);
			if (s_acl_len > 1021) s_acl_len = 1021;
			bt_log("bta: acl %u x %u", s_acl_len, s_cred_max);
		} else if (op == 0x1009 && n >= 10) {
			bt_log("bta: address %02x:%02x:%02x:%02x:%02x:%02x", p[9], p[8], p[7], p[6], p[5], p[4]);
		} else if (st) {
			bt_log("bta: hci %04x status %02x", op, st);
		}
		break;
	}
	case 0x0f: {				/* Command Status */
		unsigned op = n >= 4 ? (unsigned)(p[2] | p[3] << 8) : 0;
		if (op == s_cmd_op) s_cmd_op = 0;
		if (n >= 1 && p[0]) {
			bt_log("bta: hci %04x refused %02x", op, p[0]);
			if (op == 0x0405 || op == 0x0409) s_conn = 0;
			if (op == 0x0406 && p[0] == 0x02 && s_conn == 4)
				bta_disconnected();	/* the link had gone already: its event was lost */
			if (op == 0x0401) s_inquiry = 0;
			if (op == 0x0419) rnr_next();
		}
		break;
	}
	case 0x02: case 0x22: {			/* Inquiry Result (with RSSI) */
		unsigned m = n ? p[0] : 0, cod = code == 0x02 ? 9 : 8, clk = code == 0x02 ? 12 : 11;
		if (n < 1 + m * 14u)			/* both forms: 14 bytes each */
			break;
		for (i = 0; i < m; i++)
			dev_note(p + 1 + 6 * i, p[1 + 6 * m + i], p + 1 + cod * m + 3 * i,
				 (unsigned)(p[1 + clk * m + 2 * i] | p[2 + clk * m + 2 * i] << 8),
				 code == 0x22 ? (signed char)p[1 + 13 * m + i] : 0, 0, 0);
		break;
	}
	case 0x2f: {				/* Extended Inquiry Result: one, with its name */
		const unsigned char *nm;
		unsigned nl;
		if (n < 15)
			break;
		eir_name(p + 15, n - 15, &nm, &nl);
		dev_note(p + 1, p[7], p + 9, (unsigned)(p[12] | p[13] << 8), (signed char)p[14], nm, nl);
		break;
	}
	case 0x01:				/* Inquiry Complete */
		s_inquiry = 0;
		bt_log("bta: %d found", s_ndev);
		s_rnr = -1;
		rnr_next();
		break;
	case 0x07:				/* Remote Name Request Complete */
		if (n >= 7 && !p[0])
			dev_note(p + 1, s_rnr >= 0 ? s_dev[s_rnr].psrm : 1, s_rnr >= 0 ? s_dev[s_rnr].cod : p,
				 s_rnr >= 0 ? s_dev[s_rnr].clk : 0, s_rnr >= 0 ? s_dev[s_rnr].rssi : 0, p + 7,
				 (unsigned)strnlen((const char *)p + 7, n - 7));
		if (s_rnr >= 0) rnr_next();
		break;
	case 0x04: {				/* Connection Request: a paired pair coming back */
		static const unsigned char stay = 0x01, why = 0x0f;
		if (n < 10)
			break;
		if (s_acl == 0xffff && !s_conn && p[9] == 0x01 && key_find(p) >= 0) {
			hci_addr(0x0409, p, &stay, 1);
			memcpy(s_peer, p, 6);
			s_bta_why = "";
			s_conn = 1;
			s_we_paged = 0;
			s_conn_tick = gpt4_get_current_tick();
		} else {
			hci_addr(0x040a, p, &why, 1);
		}
		break;
	}
	case 0x03:				/* Connection Complete */
		if (n < 11 || p[9] != 0x01)
			break;
		if (p[0]) {
			bt_log("bta: connection failed %02x", p[0]);
			s_bta_why = "could not connect: are the headphones on and near?";
			s_conn = 0;
			break;
		}
		s_acl = (unsigned)(p[1] | p[2] << 8) & 0x0fff;
		memcpy(s_peer, p + 3, 6);
		s_conn = 2;
		s_used_key = 0;
		s_cred = s_cred_max;
		s_conn_tick = gpt4_get_current_tick();
		s_ch[0].st = s_ch[1].st = 0;
		s_l2want = 0;
		av_reset();
		bt_log("bta: connected, handle %03x", s_acl);
		hci_handle(0x0411, s_acl, -1);		/* Authentication Requested */
		break;
	case 0x17: {				/* Link Key Request */
		int k = n >= 6 ? key_find(p) : -1;
		if (n < 6) break;
		if (k >= 0) {
			hci_addr(0x040b, p, s_keys.k[k].key, 16);
			s_used_key = 1;
		} else {
			hci_addr(0x040c, p, 0, 0);
		}
		break;
	}
	case 0x16: {				/* PIN Code Request: an old device, 0000 */
		unsigned char pin[17] = { 4, '0', '0', '0', '0' };
		if (n >= 6) hci_addr(0x040d, p, pin, 17);
		break;
	}
	case 0x31: {				/* IO Capability Request */
		static const unsigned char io[3] = { 0x03, 0x00, 0x04 };	/* no IO, no OOB, bonding */
		if (n >= 6) hci_addr(0x042b, p, io, 3);
		break;
	}
	case 0x33:				/* User Confirmation Request: Just Works */
		if (n >= 6) hci_addr(0x042c, p, 0, 0);
		break;
	case 0x34:				/* User Passkey Request: nothing to type with */
		if (n >= 6) hci_addr(0x042f, p, 0, 0);
		break;
	case 0x18:				/* Link Key Notification */
		if (n >= 23) {
			key_store(p, p + 6, p[22]);
			bt_log("bta: paired, key type %u", p[22]);
		}
		break;
	case 0x06:				/* Authentication Complete */
		if (n < 3 || ((unsigned)(p[1] | p[2] << 8) & 0x0fff) != s_acl || s_conn == 4)
			break;
		if (!p[0]) {
			hci_handle(0x0413, s_acl, 1);	/* Set Connection Encryption */
			break;
		}
		bt_log("bta: authentication failed %02x", p[0]);
		s_bta_why = s_used_key && (p[0] == 0x05 || p[0] == 0x06) ?
			    "the headphones forgot this console: pair again" : "pairing failed";
		if (s_used_key && (p[0] == 0x05 || p[0] == 0x06))
			key_forget(key_find(s_peer));	/* their side forgot: pair again */
		bta_drop();
		break;
	case 0x08:				/* Encryption Change */
		if (n < 4 || ((unsigned)(p[1] | p[2] << 8) & 0x0fff) != s_acl || s_conn == 4)
			break;
		if (p[0] || !p[3]) {
			bt_log("bta: encryption failed %02x", p[0]);
			s_bta_why = "the link could not be secured";
			bta_drop();
			break;
		}
		s_conn = 3;
		s_conn_tick = gpt4_get_current_tick();
		if (s_we_paged && s_ch[0].st == 0)
			l2_open(0);
		break;
	case 0x05:				/* Disconnection Complete */
		if (n >= 4 && ((unsigned)(p[1] | p[2] << 8) & 0x0fff) == s_acl) {
			bt_log("bta: disconnected, reason %02x", p[3]);
			if (s_conn == 3) {		/* not asked for: asked for again a minute (on
							 * again, in range again), then off */
				s_bta_why = p[3] == 0x08 ? "the headphones went out of range" : "the headphones disconnected";
				if (!s_bta_auto || GPT_US(gpt4_get_current_tick() - s_bta_auto_tick) > BTA_AUTO_WAIT_US) {
					s_bta_auto = 1;	/* (a minute running goes on: a link they drop
							 * again and again ends with it) */
					s_bta_auto_tick = gpt4_get_current_tick();
				}
			}
			bta_disconnected();
		}
		break;
	case 0x13:				/* Number of Completed Packets */
		s_cred_tick = gpt4_get_current_tick();
		s_flushed = 0;
		for (i = 0; n >= 1 && i < p[0] && 5 + 4 * i <= n; i++)
			if (((unsigned)(p[1 + 4 * i] | p[2 + 4 * i] << 8) & 0x0fff) == s_acl)
				s_cred += (unsigned)(p[3 + 4 * i] | p[4 + 4 * i] << 8);
		if (s_cred > s_cred_max)
			s_cred = s_cred_max;
		break;
	case 0x14:				/* Mode Change: sniff would starve the stream */
		if (n >= 4 && p[3] == 2 && s_av == AV_STREAMING)
			hci_handle(0x0804, s_acl, -1);	/* Exit Sniff Mode */
		break;
	}
}

static void bta_acl(int len)
{
	unsigned h = (unsigned)(s_rx[1] | (s_rx[2] & 0x0f) << 8), pb = (s_rx[2] >> 4) & 3u;
	unsigned dlen = (unsigned)(s_rx[3] | s_rx[4] << 8), cid;
	const unsigned char *d = s_rx + 5;
	if (h != s_acl || 5u + dlen > (unsigned)len)
		return;
	if (pb != 1) {				/* a first piece: the L2CAP header tells the length */
		if (dlen < 4)
			return;
		s_l2want = 4u + (unsigned)(d[0] | d[1] << 8);
		s_l2have = 0;
		if (s_l2want > sizeof s_l2in) {
			s_l2want = 0;
			return;
		}
	} else if (!s_l2want) {
		return;
	}
	if (s_l2have + dlen > s_l2want) {
		s_l2want = 0;
		return;
	}
	memcpy(s_l2in + s_l2have, d, dlen);
	s_l2have += dlen;
	if (s_l2have < s_l2want)
		return;
	s_l2want = 0;
	cid = (unsigned)(s_l2in[2] | s_l2in[3] << 8);
	if (cid == 0x0001)
		l2_signal(s_l2in + 4, s_l2have - 4);
	else if (cid == s_ch[0].lcid && s_ch[0].st == 3)
		av_msg(s_l2in + 4, s_l2have - 4);
}

/* one frame from the controller, on the service thread */
static void bta_frame(int len)
{
	if (len >= 3 && s_rx[0] == 0x04 && 3u + s_rx[2] <= (unsigned)len)
		bta_event(s_rx + 3, s_rx[1], s_rx[2]);
	else if (len >= 5 && s_rx[0] == 0x02)
		bta_acl(len);
}

/* ---- requests (cmd_bta) and timers, on the service thread ---- */
static void bta_connect(const unsigned char *addr, unsigned psrm, unsigned clk)
{
	unsigned char m[8] = { 0x18, 0xcc, (unsigned char)psrm, 0, (unsigned char)clk,
			       (unsigned char)(clk ? (clk >> 8) | 0x80 : 0), 0x01 };	/* DM1..DH5; role switch allowed */
	if (s_acl != 0xffff || s_conn) {
		bt_log("bta: already connected");
		return;
	}
	if (s_inquiry) {
		hci(0x0402, 0, 0);			/* Inquiry Cancel */
		s_inquiry = 0;
	}
	hci_addr(0x0405, addr, m, 7);
	memcpy(s_peer, addr, 6);		/* (the page shows who) */
	s_bta_why = "";
	s_conn = 1;
	s_we_paged = 1;
	s_conn_tick = gpt4_get_current_tick();
}

static void bta_on(void)
{
	static const unsigned char mask[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x3f };
	static const unsigned char hbs[7] = { BTA_ACL_IN & 0xff, BTA_ACL_IN >> 8, 0, 8, 0, 0, 0 };
	static const unsigned char cod[3] = { 0x14, 0x08, 0x00 };	/* toy: game */
	static const unsigned char one = 1, two = 2;
	static unsigned char name[248] = "Pico Advance";
	if (s_bta_on)
		return;
	s_cq_n = 0;
	s_cmd_op = 0;
	bta_disconnected();
	bta_set_addr();
	hci(0x1005, 0, 0);				/* Read Buffer Size */
	hci(0x0c01, mask, 8);				/* Set Event Mask */
	hci(0x0c33, hbs, 7);				/* Host Buffer Size */
	hci(0x0c56, &one, 1);				/* Simple Pairing Mode */
	hci(0x0c45, &two, 1);				/* Inquiry Mode: extended */
	hci(0x0c24, cod, 3);				/* Class of Device */
	hci(0x0c13, name, 248);				/* Local Name */
	hci(0x0c1a, &two, 1);				/* Scan Enable: page scan */
	keys_load();
	s_inquiry = 0;					/* a search cut short by the last off */
	s_rnr = -1;
	s_bta_why = "";
	s_bta_on = 1;
	s_bta_off_at = 0;
	bt_log("bta: on, %u paired", s_keys.n);
	if (s_keys.n)
		bta_connect(s_keys.k[0].addr, 1, 0);
}

static void bta_request(int q, int arg)
{
	s_bta_auto = q == BQ_ON && arg == 1;	/* ON with 1: on by itself */
	s_bta_auto_tick = gpt4_get_current_tick();
	if (q == BQ_ON) {
		s_bta_off_at = 0;			/* "on" over an "off" still ending: stay on */
		bta_on();
		return;
	}
	if (!s_bta_on) {
		if (q == BQ_OFF && s_bta_own_svc) {
			s_svc_stop = 1;			/* "off" over a waiting "on": the radio off */
			s_bta_own_svc = 0;
		}
		return;
	}
	switch (q) {
	case BQ_OFF:
		bt_log("bta: off asked");
		bta_drop();
		s_bta_off_at = 1;
		s_bta_off_tick = gpt4_get_current_tick();
		break;
	case BQ_SCAN: {
		static const unsigned char inq[5] = { 0x33, 0x8b, 0x9e, 0x08, 0x00 };	/* GIAC, 10.24 s */
		if (s_inquiry || s_conn == 1) break;
		s_ndev = 0;
		s_inquiry = 1;
		hci(0x0401, inq, 5);
		break;
	}
	case BQ_PAIR:
		if (arg >= 0 && arg < s_ndev) {
			key_forget(key_find(s_dev[arg].addr));	/* a new pairing, not the old key */
			bta_connect(s_dev[arg].addr, s_dev[arg].psrm, s_dev[arg].clk);
		}
		break;
	case BQ_CONN:
		if (arg >= 0 && (unsigned)arg < s_keys.n)
			bta_connect(s_keys.k[arg].addr, 1, 0);
		break;
	case BQ_DROP:
		bta_drop();
		break;
	case BQ_FORGET:
		key_forget(arg);
		break;
	}
}

static void bta_step(void)
{
	/* each time limit reads the timer itself: a tick set earlier in this step (a request, a
	 * page, a channel opened) is then never later than the read; against a value read before
	 * it, it wraps to 330 s (unsigned) and the limit runs out at once */
#define AGE_US(t)	GPT_US(gpt4_get_current_tick() - (t))
	unsigned now;
	int q = s_bq;
	if (q) {
		s_bq = BQ_NONE;
		bta_request(q, s_bq_arg);
	}
	if (!s_bta_on)
		return;
	now = gpt4_get_current_tick();
	/* on by itself: the headphones (a power cycle: theirs still holds the old link for up to
	 * 20 s; then they page us, or answer us) asked for again for a minute, then off */
	if (s_conn) {
		s_bta_retry_tick = now;
		if (s_conn == 3 && s_bta_auto && AGE_US(s_bta_auto_tick) > BTA_AUTO_WAIT_US)
			s_bta_auto = 0;		/* the minute is over with a link up: one lost later
						 * starts a new one (a page then still ends in off) */
	} else if (s_bta_auto && !s_bta_off_at) {
		if (!s_keys.n || AGE_US(s_bta_auto_tick) > BTA_AUTO_WAIT_US) {
			bt_log("bta: no headphones answered");
			bta_request(BQ_OFF, 0);
		} else if (AGE_US(s_bta_retry_tick) > BTA_RETRY_GAP_US) {
			s_bta_retry_tick = now;
			bta_connect(s_keys.k[0].addr, 1, 0);
		}
	}
	hci_pump();
	/* they connected and opened no signalling channel: we do; they opened one and sent nothing:
	 * we lead on it */
	if (s_conn == 3 && !s_we_paged && s_ch[0].st == 0 && AGE_US(s_conn_tick) > 1500000u)
		l2_open(0);
	if (s_ch[0].st == 3 && !s_av_seen && AGE_US(s_av_tick) > 2000000u) {
		s_av_seen = 1;
		s_av = AV_DISCOVER;
		av_cmd(0x01, 0, 0);
	}
	/* our AVDTP command not answered, a channel set-up stuck, a page with no end */
	if (s_av_wait && AGE_US(s_av_tick) > 3000000u)
		av_fail("headphones did not answer");
	if ((s_ch[0].st == 1 || s_ch[0].st == 2 || s_ch[1].st == 1 || s_ch[1].st == 2) &&
	    AGE_US(s_l2_tick) > 5000000u)
		av_fail("channel set-up not answered");
	if (s_conn == 1 && AGE_US(s_conn_tick) > 20000000u) {
		s_conn = 0;
		s_bta_why = "headphones not found: are they on and near?";
		bt_log("bta: connecting given up");
	}
	if (s_conn == 2 && AGE_US(s_conn_tick) > 10000000u) {
		bt_log("bta: securing not answered");	/* an event lost on the byte pipe */
		s_bta_why = "the link could not be secured";
		bta_drop();
	}
	if (s_conn == 4 && AGE_US(s_conn_tick) > 3000000u)
		bta_drop();			/* the Disconnect lost or not answered */
	/* buffers out and none back: after 1 s the controller flushes what it holds (a fading link
	 * keeps packets with no end; Number of Completed Packets counts flushed ones too), so sound
	 * is lost, not delayed. Still none back 2 s later: the event itself was lost on the way (the
	 * byte pipe can overrun), and all are taken back */
	if (s_acl != 0xffff && s_cred < s_cred_max) {
		unsigned quiet = AGE_US(s_cred_tick);
		if (quiet > 1000000u && !s_flushed) {
			hci_handle(0x0c08, s_acl, -1);	/* Flush */
			s_flushed = 1;
		} else if (quiet > 3000000u) {
			bt_log("bta: %u buffers taken back", s_cred_max - s_cred);
			s_cred = s_cred_max;
			s_cred_tick = now;
		}
	}
	if (s_av == AV_STREAMING && s_ch[1].st == 3)
		media_pump();
	/* off: the disconnect had its time, the thread ends and the radio goes off */
	if (s_bta_off_at && (s_acl == 0xffff || AGE_US(s_bta_off_tick) > 500000u)) {
		bta_disconnected();
		s_bta_on = 0;
		s_bta_off_at = 0;
		s_svc_stop = 1;
	}
#undef AGE_US
}

/* how long the service thread may sleep: short while a stream plays */
static unsigned bta_wait_ms(void)
{
	return s_av == AV_STREAMING ? 4u : s_cq_n || s_cmd_op ? 10u : 50u;
}

/* ---- requests from other threads (cmd_bta, the Settings page) and a look for the page ---- */
static int bta_ask(int q, int arg)
{
	if (q != BQ_ON) {
		if (!s_svc_thread)			/* nothing would take it: no request left over */
			return -1;
		if (s_bq && q != BQ_OFF)
			return -2;
	}
	if (q == BQ_ON) {
		if (s_svc_thread && s_svc_stop)
			pico_bt_service_stop();		/* a thread on its way out: let it end first */
		s_bta_start_failed = 0;
		s_bq_arg = arg;
		s_bq = BQ_ON;				/* before the start: a fast failure clears it */
		if (!s_svc_thread)
			s_bta_own_svc = 1;		/* "on" started the radio: "off" may stop it */
		pico_bt_service_start();
	} else {
		s_bq_arg = arg;
		s_bq = q;
	}
	if (s_bq && s_svc_thread)
		event_signal(&s_svc_ev, true);
	return 0;
}

int pico_bta_ask(int q, int arg)
{
	return q >= BQ_ON && q <= BQ_FORGET ? bta_ask(q, arg) : -2;
}

typedef char bta_sizes_match[(BTA_DEVS == PBTA_DEVS && BTA_KEYS == PBTA_KEYS) ? 1 : -1];
void pico_bta_get(struct pico_bta_info *o)
{
	int i, n;
	memset(o, 0, sizeof *o);
	if (s_bq == BQ_OFF || s_bta_off_at || (s_svc_thread && s_svc_stop))
		o->state = PBTA_S_STOPPING;
	else if (s_bta_on)
		o->state = PBTA_S_ON;
	else if (s_bq == BQ_ON)
		o->state = !s_svc_thread && s_svc_state == SVC_FAILED ? PBTA_S_FAILED : PBTA_S_STARTING;
	else
		o->state = s_bta_start_failed ? PBTA_S_FAILED : PBTA_S_OFF;
	if (o->state != PBTA_S_ON)
		return;
	o->scanning = s_inquiry || s_rnr >= 0;
	o->conn = s_conn;
	o->playing = s_av == AV_STREAMING;
	memcpy(o->peer, s_peer, 6);
	o->why = s_bta_why;
	n = s_ndev < BTA_DEVS ? s_ndev : BTA_DEVS;
	for (i = 0; i < n; i++) {
		memcpy(o->dev[i].addr, s_dev[i].addr, 6);
		o->dev[i].audio = (s_dev[i].cod[1] & 0x1f) == 0x04;
		o->dev[i].rssi = s_dev[i].rssi;
		memcpy(o->dev[i].name, s_dev[i].name, sizeof o->dev[i].name - 1);
	}
	o->ndev = n;
	n = s_keys.n < BTA_KEYS ? (int)s_keys.n : BTA_KEYS;
	for (i = 0; i < n; i++) {
		memcpy(o->key[i].addr, s_keys.k[i].addr, 6);
		memcpy(o->key[i].name, s_keys.k[i].name, sizeof o->key[i].name - 1);
	}
	o->nkey = n;
}

/* oem bta:on|off|scan|list|pair:N|conn[:N]|drop|forget:N|tone:1|tone:0|st */
static void cmd_bta(const char *arg, void *data, unsigned sz)
{
	static const char *const err[] = { "", "bta: off (oem bta:on first)",
					   "bta: busy, the last request waits (the radio starting?)" };
	static const char *const avs[] = { "idle", "discover", "capabilities", "configuring", "configured",
					   "opening", "open", "starting", "streaming" };
	int i, n = -1;
	const char *a;
	(void)data; (void)sz;
	while (*arg == ' ' || *arg == ':') arg++;
	for (a = arg; *a && *a != ':'; a++)
		;
	if (*a == ':' && a[1] >= '0' && a[1] <= '9')
		for (n = 0, a++; *a >= '0' && *a <= '9'; a++)
			n = n * 10 + (*a - '0');
	if (!strncmp(arg, "tone", 4)) {
		s_bta_tone = n > 0;
	} else if (!strncmp(arg, "list", 4)) {
		for (i = 0; i < s_ndev; i++) {
			snprintf(s_line, sizeof s_line, "%d %02x:%02x:%02x:%02x:%02x:%02x %s%d dBm %s", i,
				 s_dev[i].addr[5], s_dev[i].addr[4], s_dev[i].addr[3], s_dev[i].addr[2],
				 s_dev[i].addr[1], s_dev[i].addr[0], (s_dev[i].cod[1] & 0x1f) == 0x04 ? "audio " : "",
				 s_dev[i].rssi, s_dev[i].name);
			fastboot_info(s_line);
		}
		for (i = 0; (unsigned)i < s_keys.n; i++) {
			snprintf(s_line, sizeof s_line, "paired %d %02x:%02x:%02x:%02x:%02x:%02x %s", i,
				 s_keys.k[i].addr[5], s_keys.k[i].addr[4], s_keys.k[i].addr[3],
				 s_keys.k[i].addr[2], s_keys.k[i].addr[1], s_keys.k[i].addr[0], s_keys.k[i].name);
			fastboot_info(s_line);
		}
	} else if (strncmp(arg, "st", 2)) {
		int q = !strncmp(arg, "on", 2) ? BQ_ON : !strncmp(arg, "off", 3) ? BQ_OFF :
			!strncmp(arg, "scan", 4) ? BQ_SCAN : !strncmp(arg, "pair", 4) && n >= 0 ? BQ_PAIR :
			!strncmp(arg, "conn", 4) ? BQ_CONN : !strncmp(arg, "drop", 4) ? BQ_DROP :
			!strncmp(arg, "forget", 6) && n >= 0 ? BQ_FORGET : BQ_NONE;
		if (q == BQ_NONE) {
			fastboot_fail("bta:on|off|scan|list|pair:N|conn[:N]|drop|forget:N|tone:1|tone:0|st");
			return;
		}
		if ((i = bta_ask(q, n < 0 ? 0 : n)) < 0) {
			fastboot_fail(err[-i]);
			return;
		}
	}
	snprintf(s_line, sizeof s_line, "bta %s, service %d, conn %d handle %03x%s, av %s%s",
		 s_bta_on ? "on" : "off", s_svc_state, s_conn, s_acl, s_inquiry ? ", scanning" : "",
		 avs[s_av >= 0 && s_av <= AV_STREAMING ? s_av : 0], s_bta_tone ? ", tone" : "");
	fastboot_info(s_line);
	snprintf(s_line, sizeof s_line, "channels %u/%u mtu %u/%u, buffers %u of %u, sent %u dropped %u",
		 s_ch[0].st, s_ch[1].st, s_ch[0].rmtu, s_ch[1].rmtu, s_cred, s_cred_max, g_bta_sent, g_bta_drop);
	fastboot_info(s_line);
	snprintf(s_line, sizeof s_line, "sbc %02x %02x bitpool %u-%u, %u frames a packet, %d found, %u paired",
		 s_av_cfg[0], s_av_cfg[1], s_av_cfg[2], s_av_cfg[3], s_nf_max, s_ndev, s_keys.n);
	fastboot_info(s_line);
	fastboot_okay("");
}
