/* proto_m8.h -- prototypes for module m8 (hack.inv.c): getdir, key binding, objnam, getobj,
 * inventory listing, mkobj, discoveries, map-cell glyph/redraw helpers.
 * Owner: the m8 agent.  Old placeholder names are kept as compatibility macros at the bottom
 * so other modules written against the old names still link. */
#ifndef PROTO_M8_H
#define PROTO_M8_H
struct obj; struct monst;

int getdir(int prompt);                          /* 0xbbda  read a direction key -> dirs[] delta (also gv_48d6) */
int dokey(void);                                 /* 0xbc62  'key' command */
int dosavekeys(void);                            /* 0xbd02  'savekeys' command */
int doloadkeys(void);                            /* 0xbd8d  'loadkeys' command */
void loadkeys(const char *name);                 /* 0xbdb9  read key map file (also HACK= keys=) */
void objnam(const struct obj *obj, char *buf);   /* 0xbe27  describe object into buf */
void useup(struct obj *obj);                     /* 0xc5ab  consume one of an inventory object */
struct obj *getobj(const char *let, const char *word);   /* 0xc6fc  ask which object */
int obj_matches(const char *let, const struct obj *obj, int flag);   /* 0xc971  class/special filter test */
void prinv(const struct obj *obj);               /* 0xcafa  print "x - <object>" line via pline */
int obj_weight(const struct obj *obj);           /* 0xcba4  weight of stack */
void listinv(const char *let);                   /* 0xcc93  list matching inventory via cornline */
struct obj *mkobj(int cls);                      /* 0xcdee  create random object (cls 0 = random class) */
int pick_by_prob(const unsigned char *tbl);      /* 0xd163  index from percent table */
void discover_class(int n, unsigned flagbit, const char *const *names,
                    const char *const *called, const char *label);   /* 0xd1b1 discoveries listing */
void set_glyph(pos_t p, int ch);                 /* 0xd278  set cell glyph + mark dirty */
void mark_cell_dirty(pos_t p);                   /* 0xd28b  flag cell for redraw, grow dirty rect */
void put_map_char(int x, int y, int ch);         /* 0xd304  draw map glyph at (x, y+1) */
int doredraw(void);                              /* 0xd32b  'redraw' command */
void show_you(void);                             /* 0xd41c  mark hero cell */
void refresh_floor_cb(pos_t p);                  /* 0xd4a8  lighting callback for fn_e41c (DS:3628 holds it) */
void newsym(pos_t p);                            /* 0xd4cf  update what the hero sees at p */
int back_to_glyph(pos_t p);                      /* 0xd5eb  background glyph of a cell */
void show_background(pos_t p);                   /* 0xd748  redisplay background glyph */
void maybe_unsee(pos_t p);                       /* 0xd791 */
void flush_dirty(void);                          /* 0xd7cb  write dirty cells to screen */

/* Tables read by callers of discover_class (globals.c / hack.inv.c) */
extern const char *const potion_name[18];   /* DS:2d22 */
extern const char *const scroll_name[18];   /* DS:2df8 */
extern const char *const wand_name[18];     /* DS:2ebc */
extern const char *const ring_name[18];     /* DS:2fcc */

/* NEEDS-GLOBAL (function, port layer): EXE f063 "cornline" -- the corner text list.
 * cornline(fmt, ...) appends a formatted line to the list; cornline(NULL, wait) ends it
 * (wait != 0: --More-- first) and restores the screen.  Not in port.h; to be provided. */
void cornline(const char *fmt, ...);

/* compatibility with old placeholder names */
#endif
