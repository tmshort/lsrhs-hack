/* SPDX-License-Identifier: CC-BY-NC-SA-4.0
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE and README.md. */
/* hack.move.h -- declarations from hack.move.c: movement, room/door/trap effects, room timers, command dispatch.
 * */
#ifndef HACK_MOVE_H
#define HACK_MOVE_H

#include "hack.h"

#define CMDWORD(c) ((unsigned)(c)->arg | ((unsigned)(c)->key << 8))
struct monst; struct room;
int domove(struct obj *obj);               /* EXE fa665 move/run/fight one step, doors, rooms, traps */
void room_slide_walls(intptr_t arg); /* EXE fb492 timer: sliding-wall room (arg = index into rooms[]) */
void room_explode(intptr_t arg);     /* EXE fb839 timer: explosive room */
void room_boulder(intptr_t arg);     /* EXE fb93c timer: boulder room */
void room_summon(intptr_t arg);      /* EXE fba2e timer: monster-summoning room */
int rhack(void);                /* EXE fba8a read a command key and dispatch through cmdtab */

#endif
