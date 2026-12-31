/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.move.h -- declarations from hack.move.c: movement, room/door/trap effects, room timers, command dispatch.
 * */
#ifndef HACK_MOVE_H
#define HACK_MOVE_H

#include "hack.h"

struct monst; struct room;
int domove(struct obj *obj);               /* EXE fa665 move/run/fight one step, doors, rooms, traps */
void room_slide_walls(intptr_t arg); /* EXE fb492 timer: sliding-wall room (arg = index into rooms[]) */
void room_explode(intptr_t arg);     /* EXE fb839 timer: explosive room */
void room_boulder(intptr_t arg);     /* EXE fb93c timer: boulder room */
void room_summon(intptr_t arg);      /* EXE fba2e timer: monster-summoning room */
int rhack(void);                /* EXE fba8a read a command key and dispatch through cmdtab */

#endif
