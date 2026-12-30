/* proto_m3.h -- prototypes for module m3 (hack.misc.c): level file I/O, done()/death/score, quit, alloc, names, poison, HACK= options, lamps, hunger, rust, start-of-game shop
 * Owner: the m3 agent.  Real signatures; old (funcs.tsv) names are given in each comment.
 * Renames:  levelname_a->set_levelname  levelname_b->delete_levelfiles  fn_4447->savemon  fn_46cc->restmon
 *           fn_4849->obj_add_count  fn_4bf9->nomul  fn_4d75->mon_line_to_you  fn_4ff7->eos  getdirkey->splitobj
 *           unblind->make_blind  fn_5500->regen_hp  goto_level_msg->losexp  docrt->tele  fn_5881->teleds_random
 *           fn_5e6d->shop_getchar
 * See analysis/NOTES_m3.md. */
#ifndef PROTO_M3_H
#define PROTO_M3_H

long score_get(void);        /* the score: a 32-bit value kept as two 16-bit words (DS:4886 low, DS:4888 high) */
void score_add(long n);      /* add n (may be negative) to the score */
#include <stdint.h>
struct obj; struct monst;

void set_levelname(int n);                        /* 0x41da build "level.N" in levelname[] */
void savelev(void);                               /* 0x4209 write level.N and free all level lists */
void savemon(int fd, struct monst *m);            /* 0x4447 write one monster (+inventory) and free it */
void getlev(void);                                /* 0x44bb read level.N (or mklev() if missing) */
struct monst *restmon(int fd, unsigned elapsed);  /* 0x46cc read one monster record; NULL at end */
void delete_levelfiles(void);                     /* 0x481f remove level.1 .. level.N */
void obj_add_count(struct obj *o, int n);         /* 0x4849 add n to the stack count (low 6 bits of ofl) */
void done(const char *how);                       /* 0x4871 game over: "died", "quit" or "escaped"; score list; exits */
void doquit(void);                                /* 0x4bc0 'quit' command */
void nomul(int nval);                             /* 0x4bf9 set multi (stop running) */
const char *an(const char *s);                    /* 0x4c43 "an" or "a" */
void shuffle(const char **tab, int n);            /* 0x4c6b shuffle pointer table */
/* void *alloc(unsigned n);  0x4cae -- declared in hack.h */
void monnam(const char *fmt, const struct monst *m); /* 0x4cd7 monster message with The/the/It/it */
void panic(const char *fmt, ...);                 /* 0x4d38 fatal error, exit(100) */
int mon_line_to_you(int n);                       /* 0x4d75 direction delta if you are within n steps of mtmp, else 0 */
void poisoned(const char *what);                  /* 0x4dc6 */
void make_blind(int n);                           /* 0x4fcf start blindness for n turns */
char *eos(char *s);                               /* 0x4ff7 end of string */
void doset1(char *opt);                           /* 0x5012 parse one HACK= option */
struct obj *splitobj(struct obj *o);              /* 0x5222 split one item off a stack */
int start_timer(int dur, timer_fn_t fn, intptr_t arg, const char *msg, int *flagp); /* 0x5273 */
void lamp_tick(struct obj *obj);                  /* 0x5304 timer callback: lantern/torch/oil flask */
void gethungry(void);                             /* 0x5414 */
void regen_hp(void);                              /* 0x5500 */
void setup_you(void);                             /* 0x5584 recompute strength-derived values */
int rust(void);                                   /* 0x5639 returns 1 if nothing rusted */
void losexp(void);                                /* 0x56f4 lose a level ("Goodbye level %d.") */
void doshell(void);                               /* 0x5752 */
int merged(const struct obj *a, const struct obj *b); /* 0x5766 can the two stacks merge? */
void tele(void);                                  /* 0x582b teleport (EXE label was docrt) */
void teleds_random(void);                         /* 0x5881 put you on a random free spot */
void startshop(void);                             /* 0x5949 start-of-game purchase menu */
void buyitem(void);                               /* 0x5e13 list shop items */
int shop_getchar(void);                           /* 0x5e6d next shop input char */

/* compatibility names used by other modules' first-pass code (same convention as proto_m8/m9) */
#endif
