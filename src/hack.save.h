/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.save.h -- declarations from hack.save.c: the portable save/restore code. */
#ifndef HACK_SAVE_H
#define HACK_SAVE_H

#include "hack.h"

#define SAVE_MAGIC   0x4b434148u   /* "HACK": first and last word of hack.sav */
#define MON_TEMPLATES 59          /* mon[8][7] and mon_extra[3] */
#define MON_TOUGHER 57            /* the first template that killed() makes tougher: shopkeeper, guard */
#define BILL_USED_UP (-1)         /* in place of an inventory index: the object follows */
#define SAVE_VERSION_MIN 4        /* the oldest format that can still be read */
#define SAVE_VERSION 5            /* format version of hack.sav (5: the changes to the monster templates, and the goods on the bill that you used up; 2: a monster's speed and armour class are words; 3: a monster saves the owner of its attack list; 4: corner_overlay and corner_width are gone) */

int port_savegame(void);        /* EXE f5a4: write hack.sav (the whole game state); 0 = success */
int lib_check_savefile(void);   /* EXE f5d1: restore an old hack.sav if there is one; 0 = restored, nonzero = start a new game */

#endif
