/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.misc.h -- declarations from hack.misc.c: level file I/O, done()/death/score, quit, alloc, names, poison, HACK= options, lamps, hunger, rust, start-of-game shop
 * (EXE offsets: analysis/NOTES_m3.md) */
#ifndef HACK_MISC_H
#define HACK_MISC_H

#include "hack.h"

/* hack.lst, the high score file: 10 records of 66 bytes */
#define REC_SIZE   66                            /* 0x42 */
#define REC_COUNT  10                            /* 0x294 bytes in hack.lst */
#define REC_LEVEL  0                             /* word */
#define REC_POINTS 2                             /* long (low word, high word) */
#define REC_NAME   6                             /* char[40] */
#define REC_KILLER 0x2e                          /* char[20] */
#define REC_NAME_LEN   40
#define REC_KILLER_LEN 20

/* a line of the start-of-game shop (the table is at DS:14c8) */
struct shopitem {                                /* 8 bytes at DS:14c8, a..z then A..F */
    const char *name;
    char olet;
    unsigned char otyp;
    unsigned short price;
    unsigned short ofl;
};

long score_get(void);        /* the score: a 32-bit value kept as two 16-bit words (DS:4886 low, DS:4888 high) */
void score_add(long n);      /* add n (may be negative) to the score */
struct obj; struct monst;

/* A level.N file starts with a magic word and a format version, so a file from an older build is ignored (the level is made
 * again) instead of being misread. */
#define LEVEL_MAGIC   0x564c4b48u   /* "HKLV" */
#define LEVEL_VERSION 1
#define SHOP_MAXQTY   COUNT_MAX
void savelev(void);                               /* 0x4209 write level.N and free all level lists */
void getlev(void);                                /* 0x44bb read level.N (or mklev() if missing) */
void delete_levelfiles(void);                     /* 0x481f remove level.1 .. level.N */
void obj_add_count(struct obj *o, int n);         /* 0x4849 add n to the stack count (low 6 bits of ofl) */
NORETURN void done(const char *how);                       /* 0x4871 game over: "died", "quit" or "escaped"; score list; exits */
int doquit(struct obj *obj);                                /* 0x4bc0 'quit' command */
void nomul(int nval);                             /* 0x4bf9 set multi (stop running) */
const char *an(const char *s);                    /* 0x4c43 "an" or "a" */
void shuffle(const char **tab, int n);            /* 0x4c6b shuffle pointer table */
/* void *alloc(unsigned n);  0x4cae -- declared in hack.h */
void monnam(const char *fmt, const struct monst *m); /* 0x4cd7 monster message with The/the/It/it */
int mon_line_to_you(int n);                       /* 0x4d75 direction delta if you are within n steps of mtmp, else 0 */
void poisoned(const char *what);                  /* 0x4dc6 */
void make_blind(int n);                           /* 0x4fcf start blindness for n turns */
char *eos(char *s);                               /* 0x4ff7 end of string */
void doset1(char *opt);                           /* 0x5012 parse one HACK= option */
struct obj *splitobj(struct obj *o);              /* 0x5222 split one item off a stack */
int start_timer(int dur, timer_fn_t fn, intptr_t arg, const char *msg, int *flagp); /* 0x5273 */
void lamp_tick(intptr_t arg);                     /* 0x5304 timer callback: lantern/torch/oil flask */
void gethungry(intptr_t arg);                            /* 0x5414 */
void regen_hp(intptr_t arg);                              /* 0x5500 */
void setup_you(void);                             /* 0x5584 recompute strength-derived values */
int rust(void);                                   /* 0x5639 returns 1 if nothing rusted */
void losexp(void);                                /* 0x56f4 lose a level ("Goodbye level %d.") */
int doshell(struct obj *obj);                               /* 0x5752 */
int merged(const struct obj *a, const struct obj *b); /* 0x5766 can the two stacks merge? */
void tele(void);                                  /* 0x582b teleport (the EXE's analysis label was docrt) */
void teleds_random(void);                         /* 0x5881 put you on a random free spot */
void startshop(void);                             /* 0x5949 start-of-game purchase menu */

#endif
