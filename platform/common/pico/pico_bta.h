/*
 * pico_bta.h - Bluetooth headphones (pico_bt_audio.inc) for the menu's Settings page
 * (emu/gba/pico_net_ui.c). The calls never block: a request goes to the Bluetooth service
 * thread, and pico_bta_get reads how things stand.
 */
#ifndef PICO_BTA_H
#define PICO_BTA_H

/* requests; ARG: PAIR a found one's index, CONN and FORGET a paired one's */
enum { PBTA_ON = 1, PBTA_OFF, PBTA_SCAN, PBTA_PAIR, PBTA_CONN, PBTA_DROP, PBTA_FORGET };
/* 0 taken; -1 Bluetooth is off (only ON works then); -2 the last request still waits */
int pico_bta_ask(int q, int arg);

enum { PBTA_S_OFF, PBTA_S_STARTING, PBTA_S_ON, PBTA_S_STOPPING, PBTA_S_FAILED };
#define PBTA_DEVS	10
#define PBTA_KEYS	4
struct pico_bta_info {
	int state;
	int scanning;
	int conn;			/* 0 none, 1 connecting, 2 securing, 3 connected, 4 letting go */
	int playing;			/* the sound goes to the headphones */
	unsigned char peer[6];		/* the headphones of conn 1 to 4 */
	const char *why;		/* the last failure, "" none */
	int ndev;			/* found in the last search */
	struct { unsigned char addr[6]; int audio; int rssi; char name[32]; } dev[PBTA_DEVS];
	int nkey;			/* paired, the newest first */
	struct { unsigned char addr[6]; char name[32]; } key[PBTA_KEYS];
};
void pico_bta_get(struct pico_bta_info *i);

#endif
