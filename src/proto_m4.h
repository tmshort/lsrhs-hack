/* proto_m4.h -- prototypes for module m4 (hack.lev.c): level generation (mklev), rooms, shop placement,
 * main()/main_loop, monster-move driver, floor-object list insertion.
 * Owner: the m4 agent.  Real signatures; descriptive names.  Legacy fn_XXXX names that other modules
 * still call are kept as thin wrappers (declared K&R at the bottom) until their callers are renamed. */
#ifndef PROTO_M4_H
#define PROTO_M4_H

/* ---- level creation (EXE 0x5f55..0x7521) ---- */
void mklev(void);                                   /* EXE f5f55 */
pos_t dodoor(pos_t p);                              /* EXE f64de: put a door in wall cell p (or reuse neighbour), returns door cell */
void mkcorr_line(pos_t a, pos_t b, int step);       /* EXE f66f7 */
pos_t dig_corridor(struct room *a, struct room *b); /* EXE f6730: -1 on failure */
void join_rooms(void);                              /* EXE f6abc */
int  pick_set_member(unsigned long mask);           /* EXE f6c74 */
struct room *find_room_via_corridor(pos_t p, struct room *avoid, pos_t from); /* EXE f6d05 */
void makemaz(void);                                 /* EXE f6e3a: bottom (maze) level */
void mktrap(pos_t p);                               /* EXE f729f */
void mkgold(pos_t p);                               /* EXE f72ef */
int  create_room(int lowx, int hix, int lowy, int hiy); /* EXE f734d */
void draw_wall_line(pos_t first, pos_t last_mid, int c_first, int c_last,
                    int t_end, int t_mid, int c_mid);   /* EXE f7521 */
void mkshop(void);                                  /* EXE f758c */

/* ---- program entry ---- */
int  main(int argc, char **argv);
int  main_loop(void);                               /* EXE f76f6 (whole of the original main) */

/* ---- helpers used by other modules ---- */
struct room *roomat(pos_t p);                       /* EXE f7af7: room containing cell p, or NULL */
void addobj(struct obj *o, struct obj **head, pos_t pos); /* EXE f7b4a (named addgold in the first pass) */
void unlight(struct obj *o);                        /* EXE f7bde: put out a lit lamp/torch, cancel its timer */
void cancel_slow_poison(void);                      /* EXE f7c1d: cancel timers whose fn is fn_29d3 */
int  dist_manhattan(pos_t a, pos_t b);              /* EXE f7c55: |dx|+|dy| between two cells */
void movemon(void);                                 /* EXE f7cb2: run dochug for every monster */

/* ---- scr/lib helpers the EXE had in its (non-reconstructed) library, needed by main_loop ---- */
int lib_check_savefile(void);   /* NEEDS-GLOBAL: EXE ff5d1. Returns 0 when an old hack.sav was found and restored,
                                 * nonzero for a fresh game.  hack.lev.c supplies a weak fallback returning 1. */

/* ---- legacy names (thin wrappers; callers in other modules still use these) ---- */
#endif
