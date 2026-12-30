/* proto_m2.h -- prototypes for module m2 (hack.obj.c): object use + fighting
 * Owner: the m2 agent.  Renamed from the fn_XXXX placeholders; old names are in
 * analysis/NOTES_m2.md.  Signatures are the real ones. */
#ifndef PROTO_M2_H
#define PROTO_M2_H
struct obj;
struct monst;

int *ring_slot(int otyp);   /* effect slot of ring type 0..13 (timer slot or -1 while worn), NULL otherwise */
void ringoff_effects(struct obj *ring);                    /* 0x2aa8 was fn_2aa8: side effects of removing a ring */
struct monst *bhit(int delta, int range, pos_t *endpos);   /* 0x2b8b was fn_2b8b: trace a missile from the player */
void buzz(int type, pos_t pos, int delta, int range);      /* 0x2c11 was fn_2c11: fire a ray (bouncing) */
void zhitm(struct monst *mp, int type);                    /* 0x2ff5 was fn_2ff5: ray hits a monster */
void strange_feeling(struct obj *obj);                     /* 0x3127 was fn_3127: no-effect potion/scroll */
void add_nutrition(int nutrition);                         /* 0x31dd was fn_31dd: eat: advance hunger clock */
void obj_uncurse_plus(struct obj *obj);                    /* 0x332d was fn_332d: uncurse, spe+1 (max +4) */
void obj_enchant_minus(struct obj *obj);                   /* 0x336c was fn_336c: spe-1 */
void docall(struct obj *obj);                              /* 0x3396 'call' an object type */
int  cantdrop(struct obj *obj);                            /* 0x3465 was fn_3465: worn/cursed? 1 = can't get rid of it */
void pickup(void);                                         /* 0x3515 was fn_3515: pick up things at your feet */
int  attmon_to_hit(struct monst *mp, struct obj *weapon, int bonus); /* 0x37d8 to-hit roll (thitmonst) */
void attack(struct monst *mp, struct obj *weapon);         /* 0x3948 damage after a hit (hmon) */
void killed(struct monst *mp);                             /* 0x3b94 you killed a monster */
void hit_msg(const char *what, struct monst *mp);          /* 0x3d28 "The %s hits it/the %s." */
void miss_msg(const char *what, struct monst *mp);         /* 0x3d63 "The %s misses it/the %s." */
int  mhitu_roll(int mlev, int dmg, int count_hit);         /* 0x3d9e was fn_3d9e: does a monster hit you? */
int  dothrow(struct obj *obj);                             /* 0x3e8b 'throw' (object already chosen) */

#endif
