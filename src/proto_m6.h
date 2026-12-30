/* proto_m6.h -- prototypes for module m6 (hack.mattk.c): monster special-attack hooks and attack effects
 * Owner: the m6 agent.  EXE offsets in comments; see analysis/NOTES_m6.md.
 *
 * Hooks take `when`: 0 per turn, 1 you bump/hit it, 2 at creation, 3 while it has engulfed you,
 * 4 broadcast event, 5 "goal position" query (returns a pos_t).  Attack effects take no arguments.
 * All use the global `mtmp` as the acting monster (as in the EXE). */
#ifndef PROTO_M6_H
#define PROTO_M6_H

typedef anyfn_t mattk_fn_t;      /* hook (int when) or effect (void); cast back before calling */

/* NEEDS-GLOBAL: shk_pos pos_t DS:4778   (hack.h's `shkp`; used as a cell position by shopkeeper_hook) */
extern pos_t shk_pos;

mattk_fn_t mattk_fn_from_code(unsigned short code);  /* attk_tab word (EXE code offset) -> handler */
mattk_fn_t mattk_hook_of(const struct monst *m);     /* handler stored just before m->mdat.attk */

int pickpocket_init(int when);          /* 0x9049 pickpocket: gold carried at creation */
int steal_gold_effect(void);            /* 0x9069 steals gold, teleports away */
int acid_blob_hook(int when);           /* 0x9112 acid blob passive acid */
int evil_eye_hook(int when);            /* 0x9200 evil eye gaze */
int purr_paralyze_effect(void);         /* 0x92bf */
int orc_archer_hook(int when);          /* 0x9305 orc: archer, hook 5 = goal */
int yellow_light_effect(void);          /* 0x933d blinding flash */
int weaken_effect(void);                /* 0x938f temporary strength loss */
int steal_object_effect(void);          /* 0x93da steals an object */
int stalactoid_hook(int when);          /* 0x9421 falling stalactoid */
int shock_effect(void);                 /* 0x94fc */
int blob_split_hook(int when);          /* 0x953d quivering blob splits */
int digest_effect(void);                /* 0x959c */
int swallow_effect(void);               /* 0x95b2 */
int centaur_hook(int when);             /* 0x95c0 */
int cockatrice_self_stone(int when);    /* 0x95cd */
int cockatrice_touch_effect(void);      /* 0x9600 */
int ghost_hook(int when);               /* 0x96c1 */
int touch_paralyze_effect(void);        /* 0x979f */
int bee_sting_effect(void);             /* 0x97ec */
int viper_bite_effect(void);            /* 0x980d */
int ice_ball_explode_effect(void);      /* 0x982e */
int crush_effect(void);                 /* 0x98b9 */
int grab_effect(void);                  /* 0x98e4 */
int rust_effect(void);                  /* 0x9925 */
int teleporter_hook(int when);          /* 0x9947 */
int level_change_effect(void);          /* 0x99a9 */
int mimic_hook(int when);               /* 0x99c4 */
int xerp_hook(int when);                /* 0x9a46 */
int phase_shifter_hook(int when);       /* 0x9a66 */
int vampire_hook(int when);             /* 0x9b16 */
int drain_level_effect(void);           /* 0x9b6f */
int chameleon_hook(int when);           /* 0x9b8f */
int dragon_hook(int when);              /* 0x9bdd */
int energar_hook(int when);             /* 0x9c2d */
int shock_paralyze_effect(void);        /* 0x9cb5 */
int floor_fiend_hook(int when);         /* 0x9cef */
int engulf_effect(void);                /* 0x9d49 (a448 engulf) */
int argus_hook(int when);               /* 0x9d51 */
int worm_hook(int when);                /* 0x9e42 */
int swallow_effect2(void);              /* 0x9e84 */
int demon_hook(int when);               /* 0x9e92 */
int vampire_bat_hook(int when);         /* 0x9ec3 */
int bite_hold_effect(void);             /* 0x9f46 */
int shopkeeper_hook(int when);          /* 0x9f8d */
int guard_hook(int when);               /* 0xa15b */
int entangle_effect(void);              /* 0xa1b0 */
int give_object_hook(int when);         /* 0xa478 */
/* file-local (static): archer_hook 0xa1d5, engulf_you 0xa448, give_random_object 0xa478,
 * maybe_summon_clone 0xa4a7, place_hidden_mimic 0xa4f9 */

/* Compatibility: the original placeholder names (used e.g. by hack.mon.c attk_fn_table). */
#endif
