/*
 * pico_profile.h - the players' profiles: each has its own saves, auto resume, settings, button
 * maps, RetroAchievements account, play time, recently played list and favorites. Shared: the
 * games, their labels, the BIOS, Wi-Fi, Bluetooth and the clock.
 *
 * The first profile (Default) keeps the card's own places, so a card from before profiles is
 * Default's as it is. Another profile's files are under /profiles/<id>/ in the same places
 * (/profiles/2/saves/gba/...): the file layer (fat_ro.c, fat_wr.c) puts every path through
 * pico_profile_path. The list and the profile in use: /gammaos/profiles.txt. A switch restarts
 * the console, so nothing read for one profile stays in memory for the next.
 */
#ifndef PICO_PROFILE_H
#define PICO_PROFILE_H

#include "fat_ro.h"

#define PROF_MAX	8
#define PROF_NAME	20		/* characters of a name, at most */

/* at boot, before anything of a profile is read; a card without the list: Default alone */
void pico_profile_load(fat_vol *v);
/* path as it is, or its place in the profile in use (in buf) */
const char *pico_profile_path(const char *path, char *buf, int cap);

int  pico_profile_count(void);
const char *pico_profile_name(int i);
int  pico_profile_current(void);	/* the index of the profile in use */
/* 0 done; -1 the list is full, the name is empty, or the card did not take it */
int  pico_profile_add(const char *name);
int  pico_profile_rename(int i, const char *name);
/* not Default, not the profile in use; its files stay on the card (profiles/<id>) */
int  pico_profile_remove(int i);
/* the card's writes finished, the list written, then a restart: does not return when it works */
int  pico_profile_switch(int i);
/* a restart from the shelf, the card's writes finished by the caller: the radios off, the boot
 * guard told the run was stable; does not return */
void pico_shelf_restart(void);

#endif
