/*
 * pico_drive.h - Pico Advance's USB drive: the SD card as a USB stick on a computer, from the shelf
 * (or from the label a card without games shows in its place).
 *
 * The console plugged into a computer while on (a host gives it an address; a charger never does)
 * shows "USB drive" and gives the computer the card: one USB mass storage drive (Bulk-Only
 * Transport, SCSI). The console makes no card access of its own until the drive ends: Eject on the
 * computer, the cable out, or B on the console. Then the card is mounted again and the games listed
 * again.
 */
#ifndef PICO_DRIVE_H
#define PICO_DRIVE_H
#include <stdint.h>
#include "fat_ro.h"

/* The SCSI side, without USB or the card (pico_drive_test.c runs it on the PC). */
struct pd_io {
	int (*in)(void *buf, unsigned len);		/* to the computer: 0, or < 0 the bus failed */
	int (*out)(void *buf, unsigned len);		/* from the computer: the bytes read, < 0 failed */
	unsigned (*rd)(uint32_t lba, uint32_t n, void *buf);	/* the card: n blocks of 512, n when done */
	unsigned (*wr)(uint32_t lba, uint32_t n, const void *buf);
};
struct pd {
	struct pd_io io;
	uint32_t blocks;	/* the card's size in blocks of 512 */
	uint8_t *buf;		/* PD_CHUNK bytes, aligned for DMA */
	uint8_t key, asc;	/* the last failure, for REQUEST SENSE */
	uint8_t ejected;	/* the computer ejected the drive */
};
#define PD_CHUNK (32u * 1024u)
/* One command (cbw: what the computer sent, len bytes), its data and its status. 0 done, 1 not a
 * command (ignored), < 0 the bus failed. */
int pd_command(struct pd *d, const uint8_t *cbw, int len);

/* The console's side (pico_drive.c, LK only) */
enum { PDS_WAIT = 1, PDS_OPEN, PDS_STOPPING, PDS_DONE };
int  pico_drive_want(void);		/* the shelf, every frame: 1 a computer is there for the drive */
int  pico_drive_begin(void);		/* the shelf: the card to the computer; 0 done */
int  pico_drive_tick(int b_pressed);	/* the shelf, every frame of the USB drive screen: PDS_* */
int  pico_drive_finish(fat_vol *v);	/* the driver, before the games are listed again: the card
					 * back to the console (v mounted again); 1 when a drive ended */
/* fastboot.c: the bulk endpoints carry the drive's commands (first: one already read, or 0) */
int  pico_drive_on(void);
void pico_drive_serve(const void *first, int len);
#endif
