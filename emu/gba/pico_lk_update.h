/*
 * pico_lk_update.h - a newer Pico Advance installed from the card at the SD gate (pico_lk_update.c)
 */
#ifndef PICO_LK_UPDATE_H
#define PICO_LK_UPDATE_H

#include "fat_ro.h"

/* 0: nothing to do; 1: lk_a and lk_b now hold the card's newer build (restart the console);
 * -1: the update failed (a message was shown; the boot goes on) */
int pico_lk_update(fat_vol *v);
/* the USB drive ended (the card read again): a newer build on the card restarts the console, so
 * the SD gate installs it; returns only when there is none (or it must wait for the battery) */
void pico_lk_update_after_drive(fat_vol *v);

#endif
