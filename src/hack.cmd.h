/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.cmd.h -- declarations from hack.cmd.c: command handlers: save, drink, read, wear/wield,
 * stairs, rings, look, eat, help, drop, inventory.
 * (EXE offsets and evidence: analysis/NOTES_m1.md.)  Handlers that take an object are called by the command dispatcher
 * with the object chosen by getobj(); the others take no arguments.  All return int 0
 * (the command table casts them to int (*)()). */
#ifndef HACK_CMD_H
#define HACK_CMD_H

#include "hack.h"
struct obj;
int dosave(struct obj *obj);                 /* 0x043c 'save': dump state to hack.sav, exit on success */
int dodrink(struct obj *obj);     /* 0x0470 'drink' (potion effects) */
int doread(struct obj *obj);      /* 0x09ba 'read' (scroll effects) */
int dosearch(struct obj *obj);               /* 0x1049 'search' */
int dowear(struct obj *obj);      /* 0x106c 'wear' (armor / shield) */
int donocmd(struct obj *obj);                /* 0x1134 unbound key: Unknown command */
int doreprint(struct obj *obj);              /* 0x1163 'reprint' (pline(NULL)) */
int doversion(struct obj *obj);              /* 0x1170 'version' */
int donull(struct obj *obj);                 /* 0x1186 'nothing' / 'rest' */
int doscore(struct obj *obj);                /* 0x118b 'score' */
int dohunger(struct obj *obj);               /* 0x11a1 'hunger' */
int dowieldq(struct obj *obj);               /* 0x1216 'weapon': show wielded weapon */
int donumber(struct obj *obj);               /* 0x1236 'number': digit typed = repeat count */
int dodown(struct obj *obj);                 /* 0x1253 'down' */
int dorings(struct obj *obj);                /* 0x12be 'rings' */
int doup(struct obj *obj);                   /* 0x12f9 'up' */
int douse(struct obj *obj);       /* 0x1374 'use': dispatch on object class */
int dolist(struct obj *obj);      /* 0x15f7 'list' (print one inventory line) */
int dotakeoff(struct obj *obj);   /* 0x1604 'take off' (ring) */
int doputon(struct obj *obj);     /* 0x1660 'put on' (ring) */
int doremove(struct obj *obj);               /* 0x17f4 'remove' (body armor) */
int dosmallview(struct obj *obj);            /* 0x186a 'small view': what is here */
int doview(struct obj *obj);                 /* 0x187c 'view': what is in sight */
/* file-local (static): pos_is_you 0x188f, pos_in_view 0x18ac */
int dofight(struct obj *obj);                /* 0x18d1 'fight'/'kill' */
int dodescribe(struct obj *obj);             /* 0x1bd6 'describe' (discoveries) */
int doeat(struct obj *obj);       /* 0x1ca4 'eat' */
int dowield(struct obj *obj);     /* 0x1e7f 'wield' */
int dozap(struct obj *obj);       /* 0x1ed8 'zap' */
int dohelp(struct obj *obj);                 /* 0x2668 'help' */
int doget(struct obj *obj);                  /* 0x270a 'get' */
int doweight(struct obj *obj);               /* 0x2728 'weight' */
int doinv(struct obj *obj);                  /* 0x273e 'inventory' */
int dounpaid(struct obj *obj);               /* 0x2772 'unpaid' */
int dodrop(struct obj *obj);      /* 0x27a4 'drop' */
int dooptions(struct obj *obj);              /* 0x297e 'options' */
int doarmor(struct obj *obj);                /* 0x2998 'armor' */
void timer_losestr(intptr_t arg);   /* losestr as a timer callback */
void losestr(int n);              /* 0x29d3: lose n strength (n<0 gain; 0 = slow-poison death) */
#endif
