/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.pri.h -- declarations from hack.pri.c: status line, pline(), dirty-rect screen
 * bookkeeping, lamp/room-light vision helpers, search, shop bill + pay. (EXE offsets: analysis/NOTES_m9.md) */
#ifndef HACK_PRI_H
#define HACK_PRI_H

#include "hack.h"

#define MSGLEN_MAX   0x45        /* messages are cut to 69 characters */
#define MSG_COLS     0x46        /* a message fits if col + len < 70 */
#define STATUS_ROW   0x18
#define CORNER_MORE_ROW 22   /* the list row above the --More-- line (the EXE's DS:4f9f is corner_ext[22]) */
#define CORNER_TALL  19      /* a corner list that reached its 20th line is closed by redrawing the whole screen (the EXE tests DS:4f99, which is corner_ext[19]) */
/* the columns of the fields on the status line, and where the line ends (without / with the hunger word) */
#define STATUS_COL_GOLD    0x0f
#define STATUS_COL_HP      0x19
#define STATUS_COL_HPMAX   0x1d
#define STATUS_COL_AC      0x26
#define STATUS_COL_STR     0x2e
#define STATUS_COL_LEVEL   0x36
#define STATUS_COL_EXP     0x39
#define STATUS_COL_HUNGER  0x42
#define STATUS_COL_END         0x3e
#define STATUS_COL_END_HUNGRY  0x4a

/* shopkeeper "mood": the peaceful field of mmode (MMODE_PEACE_MASK).  0 = angry (charges +1/3, must be calmed with gold),
 * 2 = calm (MMODE_CALM). */
#define SHK_MOOD(m)       (((m)->mmode & MMODE_PEACE_MASK) >> MMODE_PEACE_SHIFT)
#define SHK_SET_CALM(m)   ((m)->mmode = (unsigned char)(((m)->mmode & BITS_NOT(MMODE_PEACE_MASK)) | MMODE_CALM))
#define SHK_SET_ANGRY(m)  ((m)->mmode = (unsigned char)((m)->mmode & BITS_NOT(MMODE_PEACE_MASK)))
#define SHK_GOLD(m)       ((m)->mgold)    /* shopkeeper's cash: monst +0x1c */

/* corner text list limits */
#define CORN_MAXLINES 0x16
#define CORN_MAXWIDTH 0x4e

void bot(void);                          /* 0xd8b5 status line (redraw_flags bits) */
void clear_dirty_rect(void);             /* 0xdab9 */
PRINTF_LIKE(1, 2) void pline(const char *fmt, ...);        /* 0xdb10 top-line message; pline(NULL) repeats previous */
void pline_more(void);                    /* pline("--More--") the way the EXE does it: with the two-space separator */
int  ask_key(const char *accept);        /* 0xde64: read key, only chars of accept (or ESC) */
int  getlin(void);                       /* 0xdeb9: read line into linebuf, returns end key */
void swallowed_screen(void);             /* 0xdfe1 */
void prl1(pos_t p, int delta, cellfn fn);  /* 0xe051: fn(p) + fringe cells for move delta */
void litroom(void);                      /* 0xe191 */
void vision_off(pos_t p, int redisplay); /* 0xe207 */
void lamp_out(void);                     /* 0xe2f9 */
void timer_vision_on(intptr_t arg);                 /* vision_on as a timer callback */
void vision_on(void);                    /* 0xe353 */
void search_cell(pos_t p);               /* 0xe473 */
void set_cell_lit(pos_t p);              /* 0xe57d */
void mkobj_at(pos_t p);                  /* 0xe596: make an object of class mkobj_class at cell p */
void shop_walk_out(void);                /* 0xe73a */
void shopkeeper_gone(void);              /* the shopkeeper died: no shop, no bill */
int dopay(struct obj *obj);                        /* 0xe7c2 */
void addtobill(struct obj *o);           /* 0xea61 */
void sellobj(struct obj *o);             /* 0xeb01 */
void subfrombill(struct obj *o);         /* 0xecb3 */
/* file-local (static) in hack.pri.c: for_each_cell (0xe41c), c_fix_new (0xe5c1), light_cell (0xe620),
 * unsee_cell (0xe63f), unsee_if_visible (0xe6e3), see_cell_or_self (0xe719), topl_overlay (0xdd8a) */

void unsee_cell(pos_t p);   /* EXE e63f: a cell is no longer in sight; erase what was shown only while visible */
void for_each_cell(pos_t p1, pos_t p2, cellfn fn);   /* EXE e41c: call fn for every cell of the rectangle p1..p2 */

/* screen layer shared by all modules (the EXE keeps a shadow cursor in scr_x/scr_y, DS:48c2/48c4) */
void scr_gotoxy(int x, int y);  /* EXE ef22: move the cursor and update the shadow cursor */
void scr_home(void);            /* EXE ef73: cursor to (0,0) */
void scr_clreol(void);          /* EXE ef86: blank to the end of the line; on row 0 remember the column in scr_lasty */
void wait_for_space(void);      /* EXE f34e: wait for space, return or newline (used after --More--) */
void scr_clear(void);           /* EXE ef39: clear the screen and reset the message-line state */

/* EXE f063 "cornline" -- the corner text list used for inventories, menus and help.
 * cornline(fmt, ...) appends a formatted line to the list; cornline_end(wait) ends it
 * (wait != 0: --More-- first) and restores the screen.  (The EXE has one function: a NULL format means the end.) */
PRINTF_LIKE(1, 2) void cornline(const char *fmt, ...);
void cornline_end(int wait);

#endif
