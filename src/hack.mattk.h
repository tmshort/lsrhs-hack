/* SPDX-License-Identifier: CC-BY-NC-SA-4.0
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE and README.md. */
/* hack.mattk.h -- declarations from hack.mattk.c: monster special-attack hooks and attack effects
 * (EXE offsets: analysis/NOTES_m6.md)
 *
 * Hooks take `when`: 0 per turn, 1 you bump/hit it, 2 at creation, 3 while it has engulfed you,
 * 4 broadcast event, 5 "goal position" query (returns a pos_t).  Attack effects take no arguments.
 * All use the global `mtmp` as the acting monster (as in the EXE).
 * The hooks and effects themselves are static in hack.mattk.c; the other files reach them through the two
 * lookup functions below. */
#ifndef HACK_MATTK_H
#define HACK_MATTK_H

#include "hack.h"

#define KIND_SHOPKEEPER 2   /* (mb5 & MB5_PEACE_MASK) >> 2 for a shopkeeper */

mattk_fn_t mattk_fn_from_code(unsigned short code);  /* attk_tab word (EXE code offset) -> handler */
mattk_fn_t mattk_hook_of(const struct monst *m);     /* handler stored just before m->mdat.attk */

#endif
