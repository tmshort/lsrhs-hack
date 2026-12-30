/* SPDX-License-Identifier: CC-BY-NC-SA-4.0
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE and README.md. */
/* hack.mon.h -- declarations from hack.mon.c: monster turn, movement, creation, removal
 * Each function lists its EXE address. */
#ifndef HACK_MON_H
#define HACK_MON_H

#include "hack.h"

#define MON_NTEMPL (8 * 7)   /* monster templates in mon[][] */

/* attack-list word (attk_tab) */
#define AT_SIDES(w)     ((w) & 0x0f)
#define AT_DICE(w)      (((w) >> 4) & 7)
#define AT_MORE         0x0080   /* another attack word follows */
#define AT_EFFECT_HIT   0x0100   /* word is followed by an effect-function word; run it if this attack hits */
#define AT_SETHIT       0x0200   /* a hit sets hit_flag |= 1 */
#define AT_CLRHIT       0x0400   /* hit_flag &= 1 */
#define AT_MORE_IF_HIT  0x0800   /* continue with next attack only if hit_flag */
#define AT_EFFECT_IFHIT 0x1000   /* followed by an effect word; run it if hit_flag */

/* candidate step: target cell and its distance score */
struct cand { pos_t pos; int dist; };

#define GRAVE_MAX 8          /* deleted monster records kept alive until the next monster pass */

void dochug(void);                 /* EXE f7d0e: mtmp (DS:1770) takes its turn */
pos_t m_goal(void);                /* EXE f842d: movement goal of mtmp (also called by the attack hooks in hack.mattk.c) */
void steal(void);                  /* EXE f8777: mtmp steals an inventory item */
void m_throw(int raytype);         /* EXE f88de: ray attack along a line (0 missile,1 fire,2 sleep,3 cold,4 death,5 lightning) */
pos_t gold_goal(void);             /* EXE f8939: goal = gold pile in mtmp's room (special fn(5) helper) */
void justswld(const char *msg);    /* EXE f8995: mtmp swallows/engulfs you */
void youswld(const char *msg, int dmg, int limit); /* EXE f89e5: swallower damages you */
void rloc(struct monst *m);        /* EXE f8a26: teleport monster to a random cell */
void mnexto(struct monst *m);      /* EXE f8aca: put monster on a free cell near you */
void newcham(struct monst *m, const struct permonst *t); /* EXE f8bfc: change monster into template t */
struct monst *makemon(const struct permonst *pm); /* EXE f8cdb: create monster (NULL = random); mpos left 0 */
void mon_display(struct monst *m); /* EXE f8e54: draw monster at its cell */
void delmon(struct monst *m);      /* EXE f8ef6: unlink+free monster, drop its gold/loot */
void free_dead_monsters(void);     /* frees the records delmon() kept alive for the rest of the turn */
#endif
