/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.inv.h -- declarations from hack.inv.c: getdir, key binding, objnam, getobj,
 * inventory listing, mkobj, discoveries, map-cell glyph/redraw helpers.
 * */
#ifndef HACK_INV_H
#define HACK_INV_H

#include "hack.h"
struct obj; struct monst;

int getdir(int prompt);                          /* 0xbbda  read a direction key -> dirs[] delta (also u_dir) */
int dokey(struct obj *obj);                                 /* 0xbc62  'key' command */
int dosavekeys(struct obj *obj);                            /* 0xbd02  'savekeys' command */
int doloadkeys(struct obj *obj);                            /* 0xbd8d  'loadkeys' command */
void loadkeys(const char *name);                 /* 0xbdb9  read key map file (also HACK= keys=) */
void objnam(const struct obj *obj, char *buf);   /* 0xbe27  describe object into buf */
void useup(struct obj *obj);                     /* 0xc5ab  consume one of an inventory object */
struct obj *getobj(const char *let, const char *word);   /* 0xc6fc  ask which object */
void prinv(const struct obj *obj);               /* 0xcafa  print "x - <object>" line via pline */
int obj_weight(const struct obj *obj);           /* 0xcba4  weight of stack */
void listinv(const char *let);                   /* 0xcc93  list matching inventory via cornline */
struct obj *mkobj(int cls);                      /* 0xcdee  create random object (cls 0 = random class) */
void discover_class(int n, unsigned flagbit, const char *const *names,
                    char *const *called, const char *label);   /* 0xd1b1 discoveries listing */
void set_glyph(pos_t p, int ch);                 /* 0xd278  set cell glyph + mark dirty */
void mark_cell_dirty(pos_t p);                   /* 0xd28b  flag cell for redraw, grow dirty rect */
void put_map_char(int x, int y, int ch);         /* 0xd304  draw map glyph at (x, y+1) */
int doredraw(struct obj *obj);                              /* 0xd32b  'redraw' command */
void timer_show_you(intptr_t arg);                  /* show_you as a timer callback */
void show_you(void);                             /* 0xd41c  mark hero cell */
void newsym(pos_t p);                            /* 0xd4cf  update what the hero sees at p */
int back_to_glyph(pos_t p);                      /* 0xd5eb  background glyph of a cell */
void show_background(pos_t p);                   /* 0xd748  redisplay background glyph */
void maybe_unsee(pos_t p);                       /* 0xd791 */
void flush_dirty(void);                          /* 0xd7cb  write dirty cells to screen */

/* Tables read by callers of discover_class (globals.c / hack.inv.c) */

/* DS:3449: scroll type probabilities when objects are generated; the EXE also uses them as the
 * difficulty of reading a scroll (hack.cmd.c) and as its chance of vanishing (hack.obj.c). */
extern const unsigned char scroll_prob[NOBJ];

#endif
