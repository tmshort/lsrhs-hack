/* proto_m5.h -- prototypes for module m5 (hack.mon.c): monster turn, movement, creation, removal
 * Owner: the m5 agent.  Each function lists its EXE address. */
#ifndef PROTO_M5_H
#define PROTO_M5_H
struct monst; struct permonst; struct obj;
void dochug(void);                 /* EXE f7d0e: mtmp (DS:1770) takes its turn */
void mhit(void);                   /* EXE f8133: "%s%s hits!" / "hits twice" / "The %s hits N times!" */
pos_t m_goal(void);                /* EXE f842d: movement goal of mtmp (called from m6 f9305 etc.) */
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
#endif

void free_dead_monsters(void);   /* frees records delmon() kept alive for the rest of the turn */
