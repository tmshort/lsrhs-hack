/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.lev.h -- declarations from hack.lev.c: level generation (mklev), rooms, shop placement,
 * main()/main_loop, monster-move driver, floor-object list insertion.
 * Only what other files use is declared here; everything else in hack.lev.c is static. */
#ifndef HACK_LEV_H
#define HACK_LEV_H

#include "hack.h"

#define CF_MARK CF_CANSEE   /* scratch mark while building (corridor search / maze "unvisited"); the in-view bit is free then */

/* ---- level creation (EXE 0x5f55..0x7521) ---- */
void mklev(void);                                   /* EXE f5f55 */
pos_t dodoor(pos_t p);                              /* EXE f64de: put a door in wall cell p (or reuse neighbour), returns door cell */

/* ---- helpers used by other modules ---- */
struct room *roomat(pos_t p);                       /* EXE f7af7: room containing cell p, or NULL */
void addobj(struct obj *o, struct obj **head, pos_t pos); /* EXE f7b4a: add o to the list *head at cell pos (pos 0 = inventory); merges into an identical stack when it can */
void unlight(struct obj *o);                        /* EXE f7bde: put out a lit lamp/torch, cancel its timer */
void cancel_slow_poison(void);                      /* EXE f7c1d: cancel timers whose fn is losestr */
int  dist_manhattan(pos_t a, pos_t b);              /* EXE f7c55: |dx|+|dy| between two cells */
void movemon(void);                                 /* EXE f7cb2: run dochug for every monster */

#endif
