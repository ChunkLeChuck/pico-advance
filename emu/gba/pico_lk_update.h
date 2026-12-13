/*
 * pico_lk_update.h - a newer Pico Advance installed from the card at the SD gate (pico_lk_update.c)
 */
#ifndef PICO_LK_UPDATE_H
#define PICO_LK_UPDATE_H

#include "fat_ro.h"

/* 0: nothing to do; 1: lk_a and lk_b now hold the card's newer build (restart the console);
 * -1: the update failed (a message was shown; the boot goes on) */
int pico_lk_update(fat_vol *v);

#endif
