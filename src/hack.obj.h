/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.obj.h -- declarations from hack.obj.c: object use + fighting
 * (EXE offsets and evidence: analysis/NOTES_m2.md) */
#ifndef HACK_OBJ_H
#define HACK_OBJ_H

#include "hack.h"

/* accessors for the monster template copy in a struct monst */
#define MON_DEFENSE(m)  ((m)->mdat.mdefense)  /* subtracted from the hero's to-hit by melee, thrown objects and rays */
#define MON_NAME(m)     ((m)->mdat.mname)
#define MON_LETTER(m)   ((m)->mdat.mlet)
#define MON_EXP(m)      ((m)->mdat.mexp) /* experience value */
#define MON_FLAGS(m)    ((m)->mdat.mflags)

#define CELL_OPEN_MIN 5   /* cell types below 5 are wall/rock, 5 and above are open */


int *ring_slot(int otyp);   /* effect slot of ring type 0..13 (timer slot or -1 while worn), NULL otherwise */
void ringoff_effects(struct obj *ring);                    /* 0x2aa8: side effects of removing a ring */
struct monst *bhit(int delta, int range, pos_t *endpos);   /* 0x2b8b: trace a missile from the player */
void buzz(int type, pos_t pos, int delta, int range);      /* 0x2c11: fire a ray (bouncing) */
void strange_feeling(struct obj *obj);                     /* 0x3127: no-effect potion/scroll */
void add_nutrition(int nutrition);                         /* 0x31dd: eat: advance hunger clock */
void obj_uncurse_plus(struct obj *obj);                    /* 0x332d: uncurse, spe+1 (max +4) */
void obj_enchant_minus(struct obj *obj);                   /* 0x336c: spe-1 */
int docall(struct obj *obj);                              /* 0x3396 'call' an object type */
int  cantdrop(struct obj *obj);                            /* 0x3465: worn/cursed? 1 = can't get rid of it */
void pickup(void);                                         /* 0x3515: pick up things at your feet */
int  attmon_to_hit(struct monst *mp, struct obj *weapon, int bonus); /* 0x37d8 to-hit roll (thitmonst) */
void attack(struct monst *mp, struct obj *weapon);         /* 0x3948 damage after a hit (hmon) */
void killed(struct monst *mp);                             /* 0x3b94 you killed a monster */
void hit_msg(const char *what, struct monst *mp);          /* 0x3d28 "The %s hits it/the %s." */
void miss_msg(const char *what, struct monst *mp);         /* 0x3d63 "The %s misses it/the %s." */
int  mhitu_roll(int mlev, int dmg, int count_hit);         /* 0x3d9e: does a monster hit you? */
int  dothrow(struct obj *obj);                             /* 0x3e8b 'throw' (object already chosen) */

#endif
