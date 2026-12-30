/* SPDX-License-Identifier: CC-BY-NC-SA-4.0
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE and README.md. */
/* hack.move.h -- declarations from hack.move.c: movement, room/door/trap effects, room timers, command dispatch.
 * */
#ifndef HACK_MOVE_H
#define HACK_MOVE_H

#include "hack.h"

#define CMDWORD(c) ((unsigned)(c)->arg | ((unsigned)(c)->key << 8))
/* the bits of a command word (arg | key << 8): */
#define CW_CLASS_MASK   0x000f   /* with CW_ASKOBJ: the object classes getobj offers (index into getobj_classes) */
#define CW_RUN_MASK     0x0070   /* run mode, in the bits shifted down by CW_RUN_SHIFT */
#define CW_RUN_SHIFT    4
#define CW_DIRPROMPT    0x0080   /* passed to getdir: ask for the direction with a prompt */
#define CW_FIXDIR_MASK  0x0700   /* with CW_FIXDIR: the direction, an index into dirs[] */
#define CW_FIXDIR_SHIFT 8
#define CW_FIXDIR       0x0800   /* a fixed direction (the movement keys) */
#define CW_ASKDIR       0x1000   /* ask for a direction */
#define CW_ASKOBJ       0x2000   /* ask for an object */
#define CW_KEEPCOUNT    0x4000   /* keep the repeat count (multi) */
#define CW_TURN         0x8000   /* the command takes a turn (move_flag) */
struct monst; struct room;
int domove(struct obj *obj);               /* EXE fa665 move/run/fight one step, doors, rooms, traps */
void room_slide_walls(intptr_t arg); /* EXE fb492 timer: sliding-wall room (arg = index into rooms[]) */
void room_explode(intptr_t arg);     /* EXE fb839 timer: explosive room */
void room_boulder(intptr_t arg);     /* EXE fb93c timer: boulder room */
void room_summon(intptr_t arg);      /* EXE fba2e timer: monster-summoning room */
int rhack(void);                /* EXE fba8a read a command key and dispatch through cmdtab */

#endif
