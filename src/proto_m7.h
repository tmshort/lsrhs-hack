/* proto_m7.h -- prototypes for module m7 (hack.move.c): movement, room/door/trap effects, room timers, command dispatch.
 * Owner: the m7 agent. */
#ifndef PROTO_M7_H
#define PROTO_M7_H
struct monst; struct room;
int domove(void);               /* EXE fa665 move/run/fight one step, doors, rooms, traps */
void room_slide_walls(int ri);  /* EXE fb492 timer: sliding-wall room (arg = index into rooms[]) */
void room_explode(int ri);      /* EXE fb839 timer: explosive room */
void room_boulder(int ri);      /* EXE fb93c timer: boulder room */
void room_summon(int ri);       /* EXE fba2e timer: monster-summoning room */
int rhack(void);                /* EXE fba8a read a command key and dispatch through cmdtab */

/* Compatibility aliases for the old placeholder names (strong definitions override the weak stubs). */
#endif
