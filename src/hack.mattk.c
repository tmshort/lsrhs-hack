/* hack.mattk.c -- monster special-attack / hook handlers (module m6).
 *
 * EXE code range 0x9049..0xa665.  Reconstructed from analysis/decomp.c.
 *
 * Every monster template's `attk` field points into attk_tab[]; the word just
 * BEFORE that pointer is either a handler's code offset (the "hook") or plain
 * attack data.  Whether a hook exists / when it is called is controlled by bits
 * of permonst.mflags (the private copy in monst.mdat.mflags):
 *
 *      0x04  hook(0) once per turn from dochug (when mb4 bit 0x20 clear)
 *      0x08  hook(1) when you bump into / attack the monster (domove)
 *      0x10  hook(2) once at creation (makemon);  also hook(0) from newcham
 *      0x20  hook(3) every turn while the monster has engulfed you (u_stuck)
 *      0x40  hook(4) broadcast event for all visible monsters (dochug case 1)
 *      0x80  hook(5) "where do you want to go?" -- returns a goal position  (GUESS)
 *
 * Other table entries (e.g. steal_gold_effect, purr_paralyze_effect, shock_effect ...) are *attack effect*
 * functions referenced from the attack lists: called with no arguments when
 * the attack hits.  All of them are written as `int f(int)` / `int f(void)`
 * and are reachable through mattk_fn_from_code().
 *
 * monst.mb4 bits (GUESS names):   0x04 hiding/dormant (dochug skips)   0x08 invisible
 *                                 0x10 shape changed                    0x20 unknown
 *                                 0x40 unknown (invisibility display)
 * monst.mb5 low 2 bits = mode:    0 normal, 1 fleeing(GUESS), 2 dormant until you are
 *                                 in view, 3 frozen.  bits 2..3 = monster kind
 *                                 (2 == shopkeeper).
 *
 * Positions are pos_t indices (see hack.h), so DS-address arithmetic in the
 * EXE ("+0x30" == "+24 cells") is written in cell units.
 */
#include <stdint.h>
#include "hack.h"
#include "port.h"

/* ------------------------------------------------------------------------ */
/* local names for flag bits and for globals whose role is known here         */

#define MF_TURN_HOOK     0x0004
#define MF_BUMP_HOOK     0x0008
#define MF_CREATE_HOOK   0x0010
#define MF_SWALLOW_HOOK  0x0020
#define MF_EVENT_HOOK    0x0040

#define MB4_HIDING       0x04
#define MB4_INVIS        0x08
#define MB4_SHAPESHIFTED 0x10
#define MB4_X20          0x20   /* "cancelled" per m5 (no special abilities); tested by stalactoid and dochug */
#define MB4_X40          0x40   /* unknown; tested by phase-shifter invisibility */

#define MODE_NORMAL      0
#define MODE_FLEE        1      /* GUESS: set after a thief teleports away */
#define MODE_DORMANT     2
#define MODE_FROZEN      3
#define MB5_MODE_MASK    0x03
#define MB5_KIND_MASK    0x0c
#define KIND_SHOPKEEPER  2

#define REDRAW_GOLD      0x02
#define REDRAW_HP        0x04

#define DOOR_GLYPH       0xb0   /* CP437 shade char: shop door glyph (GUESS) */

/* globals used under descriptive names (offsets from names.tsv / decomp) */
#define u_runmode        gv_4850   /* DS:4850 run/rush mode; 4 = rush, 5 = fight-run (GUESS) */
#define u_str            gv_488a   /* DS:488a current strength (losestr adjusts it) */
#define u_slow_flag      gv_489e   /* DS:489e timer slot index of "You slow down." */
#define u_confused       gv_48a0   /* DS:48a0 timer slot index of confusion */
#define u_invisible      gv_48a2   /* DS:48a2 invisible (timer "no longer invisible") */
#define u_see_invis      gv_48b4   /* DS:48b4 see-invisible timer */
#define u_poison_res     gv_48ba   /* DS:48ba poison / strength-loss resistance (GUESS) */
#define u_cold_res       gv_48bc   /* DS:48bc cold resistance */
#define u_free_action    gv_48be   /* DS:48be paralysis/sleep resistance (GUESS) */
#define u_swallowed      gv_489c   /* DS:489c nonzero while engulfed */
#define u_trap_turns     gv_4898   /* DS:4898 (unused here) */

/* NEEDS-GLOBAL: shk_pos pos_t DS:4778 (hack.h calls this "shk_pos"/monst*, but
 * shopkeeper_hook uses it as a cell position: the shop-door cell). */

/* Floor-object list: the EXE's object list is DS:4608 (hack.h names it `fgold`)
 * and the gold list is DS:4604 (hack.h: `fobj`).  Both list types start with
 * {next, pos}, so these casts are safe whichever way hack.h ends up typed. */
#define FLOOR_OBJ_HEAD()      (fobj)
#define SET_FLOOR_OBJ_HEAD(o) (fobj = (o))
#define GOLD_LIST_HEAD()      ((struct obj *)(void *)fgold)

/* NEEDS-HACK.H: monst.mw1e (EXE +0x1e) is the monster's inventory list head
 * (struct obj *), declared `int` in hack.h; 64-bit pointers do not fit, so (like m5)
 * we use the mon_loot_get/set accessors from proto_m5.h.  All accesses go
 * through these two helpers so only they need changing. */
static struct obj *minvent_get(struct monst *m) { return (m)->minvent; }   /* m5's side table until hack.h is fixed */
static void minvent_set(struct monst *m, struct obj *o) { (m)->minvent = o; }

#define PTRCAST(T, x) ((T)(intptr_t)(x))   /* for results of fn_xxxx() still declared int */

/* ------------------------------------------------------------------------ */
/* thin wrappers around other modules' functions (current names), so a rename
 * elsewhere needs a one-line change here                                      */

static void m6_nomul(int n)               { nomul(n); }                     /* EXE f4bf9 */
static int  m6_dir_to_you(int n)          { return mon_line_to_you(n); }              /* EXE f4d75: direction (cell delta) if you are within n steps in a straight line, else 0 */
static int  m6_dist(pos_t a, pos_t b)     { return dist_manhattan(a, b); }           /* EXE f7c55: distance between cells */
static void m6_teleport_mon(struct monst *m)   { rloc(m); }               /* m5 rloc, EXE f8a26 */
static void m6_relocate_near(struct monst *m)  { mnexto(m); }               /* m5 mnexto, EXE f8aca */
static void m6_redisplay(struct monst *m)      { mon_display(m); }               /* m5 mon_display, EXE f8e54 */
static void m6_wake_display(struct monst *m)   { delmon(m); }               /* m5 delmon, EXE f8ef6 */
static void m6_erase_glyph(pos_t p)       { show_background(p); }                     /* EXE fd748: erase the monster glyph at a cell */
static void m6_show_glyph(pos_t p, int ch){ set_glyph(p, ch); }                 /* EXE fd278: draw character at a cell */

/* EXE f88de (m5 names it m_throw(const char *msg), but its parameter is really a RAY TYPE:
 * 0 magic missile, 1 fire, 2 sleep, 3 cold, 4 death, 5 lightning -- index into the DS:0ac8
 * name table used by buzz).  Reimplemented here so the integer argument is correct. */
static void m6_zap_ray(int type)
{
    int dir;
    pos_t end;
    struct monst *first;

    if (u_swallowed != 0)
        return;
    dir = m6_dir_to_you(8);
    if (dir != 0) {
        first = bhit(-dir, 8, &end);
        if (first == mtmp) {
            m6_nomul(0);
            buzz(type, mtmp->mpos, dir, 20);   /* EXE f2c11 */
        }
    }
}

/* the weapon names printed by "Your %s corrodes!" -- DS:3108 pointer table,
 * indexed by obj.otyp for weapons (olet ')') */
static const char *const weapon_name[14] = {
    "arrow", "sling bullet", "crossbow bolt", "dart", "mace", "axe", "flail",
    "long sword", "two handed sword", "dagger", "spear", "bow", "sling", "crossbow"
};

/* ------------------------------------------------------------------------ */
/* small helpers                                                              */

static struct monst *m6_m_at(pos_t p)      /* EXE f546(p, fmon) */
{
    struct monst *m;
    for (m = fmon; m; m = m->nmon)
        if (m->mpos == p)
            return m;
    return NULL;
}

static void set_mode(struct monst *m, int mode)
{
    m->mb5 = (unsigned char)((m->mb5 & ~MB5_MODE_MASK) | mode);
}

/* subtract damage from your hit points, flag the status line */
static void hurt_you(int dmg)
{
    u_hp -= dmg;
    redraw_flags |= REDRAW_HP;
}

static int obj_spe(const struct obj *o)    /* signed enchantment: ofl >> 10, arithmetic shift */
{
    return (int)((short)o->ofl) >> 10;
}

static struct obj *new_inv_obj(char olet, unsigned char otyp, unsigned short ofl)
{
    struct obj *o = alloc(sizeof *o);       /* EXE: alloc(8) + copy of 8 template bytes */
    o->nobj = NULL;
    o->opos = 0;
    o->olet = olet;
    o->otyp = otyp;
    o->ofl = ofl;
    return o;
}

static void random_enchant(struct obj *o)  /* ofl = (ofl & 0x3ff) | (rn2(7)-3) << 10 */
{
    int e;
    o->ofl &= 0x3ff;
    e = rn1(7, -3);
    o->ofl = (unsigned short)(o->ofl | (((unsigned)e << 10) & 0xffff));
}

static void minvent_push(struct monst *m, struct obj *o)
{
    o->nobj = minvent_get(m);
    minvent_set(m, o);
}

/* remove `o` from the monster's inventory chain (EXE f560) */
static void minvent_remove(struct monst *m, struct obj *o)
{
    struct obj *p = minvent_get(m);
    if (p == o) {
        minvent_set(m, o->nobj);
        return;
    }
    while (p) {
        if (p->nobj == o) {
            p->nobj = o->nobj;
            return;
        }
        p = p->nobj;
    }
}

/* ======================================================================== */
/* forward declarations of file-local routines                                */
static void archer_hook(int when);
static void engulf_you(void);
static void give_random_object(void);
static void maybe_summon_clone(void);
static void place_hidden_mimic(int force_door);

/* ======================================================================== */

/* EXE f9049: pickpocket creation hook -- amount of gold carried */
int pickpocket_init(int when)
{
    (void)when;
    mtmp->mw1c = d(dlevel, 35) + 1;
    return 0;
}

/* EXE f9069: attack effect -- steal some gold, then teleport away */
int steal_gold_effect(void)
{
    unsigned amount;
    long score;

    if (u_gold != 0) {
        if (rn2(2) == 0) {
            amount = (unsigned)rnd((int)u_gold);
            if ((int)amount < 200) {
                amount = 200;
                if (u_gold < 200)
                    amount = u_gold;
            }
            u_gold -= amount;
            mtmp->mw1c += (int)amount;
            score = ((long)u_score_hi << 16) | u_score_lo;
            if (score > (long)(int)amount) {      /* EXE long compare via f819 */
                score -= (long)(int)amount;
                u_score_lo = (unsigned)(score & 0xffff);
                u_score_hi = (int)(score >> 16);
            }
            redraw_flags |= REDRAW_GOLD;
            m6_teleport_mon(mtmp);
            set_mode(mtmp, MODE_FLEE);
            pline("Your purse feels lighter.");
        }
    }
    return 0;
}

/* EXE f9112: acid blob -- passive acid when you hit it (hook 1) */
int acid_blob_hook(int when)
{
    int dmg;
    (void)when;

    mtmp->mhp -= 2;
    if (mtmp->mhp < 1) {
        killed(mtmp);
        return 0;
    }
    if (u_runmode < 4)
        monnam("You hit %s%s!", mtmp);
    if (rn2(2) != 0) {
        dmg = rnd(6);
        redraw_flags |= REDRAW_HP;
        u_hp -= dmg;
        if (u_hp < 1)
            killer = mtmp->mdat.mname;
        monnam("You are splashed by %s%s's acid!", mtmp);
        if (u_runmode == 4 && u_hp < (u_hpmax >> 2)) {
            pline("You are losing!");
            m6_nomul(0);
        }
    }
    if (rn2(6) == 0 && uwep != NULL && uwep->olet == ')' && OBJ_LOW6(uwep) == 1) {
        pline("Your %s corrodes!", weapon_name[uwep->otyp]);
        obj_enchant_minus(uwep);           /* EXE f336c: spe - 1 */
    }
    return 0;
}

/* EXE f9200: evil eye -- gaze paralyses you (hook 0); reflects on itself (hook 4) */
int evil_eye_hook(int when)
{
    if (when == 4) {
        if (rn2(3) != 0 || (mtmp->mb5 & MB5_MODE_MASK) == MODE_FROZEN)
            return 0;
        monnam("%s%s transfixes itself.", mtmp);
        set_mode(mtmp, MODE_FROZEN);
    } else if (when == 0) {
        if ((LEVL(mtmp->mpos).fl & CELL_FL_20) != 0 && multi >= 0 && u_free_action == 0) {
            if (rn2(3) == 0) {
                monnam("You are frozen by %s%ss gaze!", mtmp);
                m6_nomul(-rn1(10, 5));
            }
        }
    }
    return 0;
}

/* EXE f92bf: attack effect -- purr paralyses you */
int purr_paralyze_effect(void)
{
    if (multi >= 0) {
        if (rn2(3) == 0) {
            monnam("%s%s's purr paralyzes you!", mtmp);
            m6_nomul(-rn1(10, 4));
        }
    }
    return 0;
}

/* EXE f9305: orc -- archer (hooks 0, 2; hook 5 = goal position) */
int orc_archer_hook(int when)
{
    if (when == 5)
        return gold_goal();
    if (when == 2 || when == 0) {
        archer_hook(when);
        return 0;
    }
    return 0;
}

/* EXE f933d: yellow light explodes and blinds you */
int yellow_light_effect(void)
{
    if ((LEVL(mtmp->mpos).fl & CELL_FL_20) == 0) {
        pline("You hear a funny popping noise.");
    } else {
        m6_erase_glyph(mtmp->mpos);
        pline("A yellow flash blinds you!");
        make_blind(d(4, 12));                 /* EXE f4fcf: start the blindness timer */
    }
    m6_wake_display(mtmp);
    return 0;
}

/* EXE f938f: attack effect -- temporary strength loss */
int weaken_effect(void)
{
    if (u_poison_res == 0) {
        if (rn2(2) == 0) {
            pline("You feel weaker!");
            losestr(1);                    /* EXE f29d3: change strength */
            start_timer(600, TIMER_FN(losestr), -1, NULL, NULL);   /* restore it in 600 turns */
        }
    }
    return 0;
}

/* EXE f93da: attack effect -- steal an object, then teleport away */
int steal_object_effect(void)
{
    if (invent != NULL) {
        if (rn2(3) != 0) {
            steal();
            m6_teleport_mon(mtmp);
            set_mode(mtmp, MODE_FLEE);
        }
    }
    return 0;
}

/* EXE f9421: stalactoid -- hides on the ceiling (hook 2), drops on you (hook 1) */
int stalactoid_hook(int when)
{
    int ac, dmg;

    if (when == 2) {
        mtmp->mb4 |= (MB4_HIDING | MB4_INVIS);
        m6_teleport_mon(mtmp);
    } else if (when == 1) {
        ac = u_ac;
        if (rnd(20) < 15 - ac
            && LEVL(mtmp->mpos).scrsym != (unsigned char)mtmp->mdat.mlet
            && (mtmp->mb4 & MB4_X20) == 0) {
            dmg = d(4, 6);
            hurt_you(dmg);
            if (u_hp < 1)
                killer = "falling stalactoid";
            pline("You are impaled by a falling stalactoid!");
        } else {
            pline("You duck a falling stalactoid!");
        }
        mtmp->mb4 &= ~(MB4_HIDING | MB4_INVIS);
        mtmp->mdat.mflags &= (unsigned short)~MF_BUMP_HOOK;
        m6_redisplay(mtmp);
    }
    return 0;
}

/* EXE f94fc: attack effect -- electric shock */
int shock_effect(void)
{
    int dmg;
    if (rn2(2) == 0) {
        dmg = d(2, 4);
        u_hp -= dmg;
        redraw_flags |= REDRAW_HP;
        monnam("%s%s shocks you!", mtmp);
    }
    return 0;
}

/* EXE f953d: quivering blob -- splits in two when hit (hook 1) */
int blob_split_hook(int when)
{
    struct monst *clone;
    int hd;
    (void)when;

    if (mtmp->mdat.mhd == 0) {
        killed(mtmp);
        return 0;
    }
    monnam("%s%s quivers!", mtmp);
    makemon(mtmp->data);
    clone = fmon;                          /* makemon links the new monster at the head */
    hd = mtmp->mdat.mhd;
    clone->mdat.mhd = (short)hd;
    mtmp->mdat.mhd = (short)(hd / 2);
    clone->mdat.mhd = (short)(clone->mdat.mhd / 2);
    m6_relocate_near(clone);
    return 0;
}

/* EXE f959c: attack effect -- digest you (damage 5, dies at 6th turn) */
int digest_effect(void)
{
    youswld("%s%s digests you!", 5, 6);   /* EXE f89e5: engulfed-damage step */
    return 0;
}

/* EXE f95b2: attack effect -- swallow you */
int swallow_effect(void)
{
    justswld("%s%s swallows you!");        /* EXE f8995: engulf you */
    return 0;
}

/* EXE f95c0: centaur -- archer hook */
int centaur_hook(int when)
{
    archer_hook(when);
    return 0;
}

/* EXE f95cd: cockatrice -- turns itself to stone (hook 4) */
int cockatrice_self_stone(int when)
{
    (void)when;
    if (rn2(2) == 0) {
        monnam("%s%s turns itself to stone.", mtmp);
        killed(mtmp);
    }
    return 0;
}

/* EXE f9600: attack effect -- touch of stoning / "drugged out" effects */
int cockatrice_touch_effect(void)
{
    if (u_free_action == 0) {
        if (rn2(4) != 0) {
            if (rn2(7) == 0) {
                pline("You get turned to stone!");
                u_hp = -1;
                redraw_flags |= REDRAW_HP;
                return 0;
            }
            pline("You feel real drugged out now.");
            switch (rn2(4)) {
            case 2:
                start_timer(d(3, 3), NULL, 0, "You slow down.", &u_slow_flag);
                break;
            case 1:
                m6_nomul(-d(4, 2));
                break;
            case 0:
                start_timer(d(4, 4), NULL, 0, "You feel less confused now.", &u_confused);
                break;
            }
        }
    }
    return 0;
}

/* EXE f96c1: ghost -- fades in/out (hook 0), moans paralyse you when close */
int ghost_hook(int when)
{
    pos_t p;
    (void)when;

    if ((mtmp->mb4 & MB4_INVIS) == 0) {
        if (rn2(10) == 0) {
            mtmp->mb4 |= MB4_INVIS;
            p = mtmp->mpos;
            if (levl[p].scrsym == (unsigned char)mtmp->mdat.mlet)
                m6_erase_glyph(p);
            m6_redisplay(mtmp);
        }
    } else {
        if (rn2(2) != 0) {
            mtmp->mb4 &= (unsigned char)~MB4_INVIS;
            if ((LEVL(mtmp->mpos).fl & CELL_FL_20) != 0)
                m6_show_glyph(mtmp->mpos, mtmp->mdat.mlet);
        }
    }
    if (rn2(7) == 0 && u_free_action == 0) {
        if (m6_dist(u_pos, mtmp->mpos) < 4 && multi >= 0) {
            monnam("%s%s's moans have paralyzed you!", mtmp);
            m6_nomul(-10);
            return 0;
        }
    }
    return 0;
}

/* EXE f979f: attack effect -- touch paralyses you */
int touch_paralyze_effect(void)
{
    if (rn2(6) == 0 && u_free_action == 0 && multi >= 0) {
        monnam("%s%s's touch has paralyzed you!", mtmp);
        m6_nomul(-d(3, 6));
        return 0;
    }
    return 0;
}

/* EXE f97ec: killer bee sting */
int bee_sting_effect(void)
{
    if (rn2(6) == 0)
        poisoned("bee's sting");
    return 0;
}

/* EXE f980d: viper bite */
int viper_bite_effect(void)
{
    if (rn2(7) == 0)
        poisoned("viper's bite");
    return 0;
}

/* EXE f982e: ice ball explodes (cold damage) */
int ice_ball_explode_effect(void)
{
    unsigned lev;
    int dice, dmg;

    monnam("%s%s explodes!", mtmp);
    if (u_cold_res == 0) {
        lev = (unsigned)u_lev;
        if ((unsigned)rnd(20) < 17u - (lev >> 1))
            dice = 6;
        else
            dice = 3;
    } else {
        pline("You don't feel cold!");
        dice = 1;
    }
    dmg = d(dice, 6);
    redraw_flags |= REDRAW_HP;
    u_hp -= dmg;
    if (u_hp < 1)
        killer = mtmp->mdat.mname;
    m6_wake_display(mtmp);
    return 0;
}

/* EXE f98b9: attack effect -- bear hug */
int crush_effect(void)
{
    int dmg = d(2, 8);
    u_hp -= dmg;
    redraw_flags |= REDRAW_HP;
    pline("You are being crushed.");
    return 0;
}

/* EXE f98e4: attack effect -- grab you */
int grab_effect(void)
{
    int dmg;
    if (u_stuck == NULL) {
        u_stuck = mtmp;
        dmg = d(2, 8);
        u_hp -= dmg;
        redraw_flags |= REDRAW_HP;
        monnam("%s%s has grabbed you!", mtmp);
    }
    return 0;
}

/* EXE f9925: attack effect -- rust your armor */
int rust_effect(void)
{
    if (u_free_action == 0) {
        if (rn2(5) == 0)
            rust();
    }
    return 0;
}

/* EXE f9947: teleporter -- teleports itself or hops next to you (hook 0) */
int teleporter_hook(int when)
{
    pos_t oldpos;
    (void)when;

    if (rn2(10) != 0)
        return 0;
    if (rn2(4) != 0) {
        m6_teleport_mon(mtmp);
        return 0;
    }
    oldpos = mtmp->mpos;
    m6_relocate_near(mtmp);
    if (levl[oldpos].scrsym == (unsigned char)mtmp->mdat.mlet)
        m6_erase_glyph(oldpos);
    return 0;
}

/* EXE f99a9: attack effect -- 1 in 5 chance of changing level */
int level_change_effect(void)
{
    if (rn2(5) == 0)
        losexp();
    return 0;
}

/* EXE f99c4: faker (mimic) -- hides (hook 2), revealed when you touch it (hook 1) */
int mimic_hook(int when)
{
    if (when == 2) {
        mtmp->mb4 |= (MB4_HIDING | MB4_INVIS);
        place_hidden_mimic(0);
    } else if (when == 1) {
        if ((LEVL(mtmp->mpos).fl & CELL_FL_20) != 0)
            pline("That's a %s!", mtmp->mdat.mname);
        mtmp->mb4 &= ~(MB4_HIDING | MB4_INVIS);
        mtmp->mdat.mflags &= (unsigned short)~MF_BUMP_HOOK;
        u_stuck = mtmp;
        m6_redisplay(mtmp);
    }
    return 0;
}

/* EXE f9a46: xerp -- 2 in 3 chance each turn of using its ranged attack type 0 */
int xerp_hook(int when)
{
    (void)when;
    if (rn2(3) != 0)
        m6_zap_ray(0);                       /* EXE f88de: monster breath/zap, ray type 0 */
    return 0;
}

/* EXE f9a66: phase shifter -- flickers in and out of sight (hook 0), starts invisible (hook 2) */
int phase_shifter_hook(int when)
{
    pos_t p;
    unsigned char b4;

    if (when == 2) {
        mtmp->mb4 |= MB4_INVIS;
    } else if (when == 0 && rn2(10) != 0) {
        p = mtmp->mpos;
        b4 = mtmp->mb4;
        if ((b4 & MB4_INVIS) == 0) {
            b4 = mtmp->mb4;
            mtmp->mb4 |= MB4_INVIS;
            if ((b4 & MB4_X40) == 0 && u_see_invis == 0 && (LEVL(p).fl & CELL_FL_20) != 0)
                m6_erase_glyph(p);
        } else {
            mtmp->mb4 = (unsigned char)(b4 & ~MB4_INVIS);
            if ((LEVL(p).fl & CELL_FL_20) != 0)
                m6_show_glyph(p, mtmp->mdat.mlet);
        }
    }
    return 0;
}

/* EXE f9b16: vampire -- gets a random object (hook 2), turns into a vampire bat (hook 0) */
int vampire_hook(int when)
{
    if (when == 2) {
        give_random_object();
    } else if (when == 0) {
        if (rn2(20) != 0)
            return 0;
        mtmp->data = &mon_extra[0];        /* vampire bat template, DS:2632 */
        mtmp->mdat = mon_extra[0];
        m6_redisplay(mtmp);
    }
    return 0;
}

/* EXE f9b6f: attack effect -- lose 4 hp, 1 in 3 chance of changing level */
int drain_level_effect(void)
{
    u_hp -= 4;                            /* note: EXE does not set the redraw flag here */
    if (rn2(3) == 0)
        losexp();
    return 0;
}

/* EXE f9b8f: chameleon -- becomes a random monster (hook 2) */
int chameleon_hook(int when)
{
    int lev, idx;
    (void)when;

    mtmp->mb4 |= MB4_SHAPESHIFTED;
    lev = rn1(6, 2);
    idx = rn2(7);
    newcham(mtmp, &mon[lev][idx]);        /* EXE f8bfc: change monster form to the template */
    return 0;
}

/* EXE f9bdd: dragon -- 80 hp at creation (hook 2), breath (hook 0), goal (hook 5) */
int dragon_hook(int when)
{
    if (when == 5)
        return gold_goal();
    if (when == 2) {
        mtmp->mhp = 0x50;
        mtmp->orig_hp = 0x50;
    } else if (when == 0) {
        if (rn2(2) != 0)
            m6_zap_ray(1);
    }
    return 0;
}

/* EXE f9c2d: energar -- electrifies a metal weapon you hit it with (hook 1), breath (hook 0) */
int energar_hook(int when)
{
    int dmg;

    if (when == 1) {
        if (uwep != NULL && uwep->olet == ')') {
            monnam("%s%s electrifies you!", mtmp);
            dmg = d(4, 5);
            redraw_flags |= REDRAW_HP;
            u_hp -= dmg;
            if (u_hp < 1)
                killer = mtmp->mdat.mname;
            m6_nomul(0);
        }
    } else if (when == 0) {
        if (rn2(4) != 0)
            m6_zap_ray(5);
    }
    return 0;
}

/* EXE f9cb5: attack effect -- shocks paralyse you */
int shock_paralyze_effect(void)
{
    if (rn2(3) != 0) {
        monnam("%s%s's shocks have paralyzed you!", mtmp);
        m6_nomul(-rn1(10, 4));
    }
    return 0;
}

/* EXE f9cef: floor fiend -- hooks 3 (crush while swallowed), 2 (hides), 1 (engulfs you) */
int floor_fiend_hook(int when)
{
    if (when == 3) {
        youswld("%s%s crushes you!", 20 - u_ac, 5);
    } else if (when == 2) {
        mtmp->mb4 |= (MB4_HIDING | MB4_INVIS);
        m6_teleport_mon(mtmp);
    } else if (when == 1) {
        engulf_you();
    }
    return 0;
}

/* EXE f9d49: landshark -- attack effect: engulfs you */
int engulf_effect(void)
{
    engulf_you();
    return 0;
}

/* EXE f9d51: argus -- flute (hook 0), carries a gem (hook 2) */
int argus_hook(int when)
{
    struct obj *first;

    if (when == 2) {
        mkobj('*');                      /* EXE fcdee: make an object of class '*' on the floor list */
        first = FLOOR_OBJ_HEAD();          /* move that new object into the monster's pack */
        {
            struct obj *oldinv = minvent_get(mtmp);
            struct obj *next = first->nobj;
            minvent_set(mtmp, first);
            first->nobj = oldinv;
            SET_FLOOR_OBJ_HEAD(next);
        }
        set_mode(mtmp, MODE_FLEE);
    } else if (when == 0) {
        if ((mtmp->mb5 & MB5_MODE_MASK) != MODE_FLEE)
            set_mode(mtmp, MODE_FLEE);
        if (m6_dir_to_you(4) != 0) {
            if (rn2(10) == 0) {
                monnam("%s%s plays its flute and puts you to sleep.", mtmp);
                m6_nomul(rn1(20, 20));     /* sic: positive count in the EXE */
                m6_teleport_mon(mtmp);
                return 0;
            }
        }
        if (mtmp->mhp < (mtmp->orig_hp >> 1)) {
            if (m6_dir_to_you(2) != 0) {
                m6_teleport_mon(mtmp);
                return 0;
            }
        }
    }
    return 0;
}

/* EXE f9e42: mega-worm -- digests you while swallowed (hook 3), swallows (hook 1) */
int worm_hook(int when)
{
    if (when == 3)
        youswld("%s%s digests you!", d(2, 4), 12);
    else if (when == 1)
        justswld("%s%s swallows you!");
    return 0;
}

/* EXE f9e84: attack effect -- swallow you */
int swallow_effect2(void)
{
    justswld("%s%s swallows you!");
    return 0;
}

/* EXE f9e92: demon -- gets an object (hook 2), summons a fellow demon (hook 0) */
int demon_hook(int when)
{
    if (when == 2) {
        give_random_object();
    } else if (when == 0) {
        if (rn2(3) != 0)
            maybe_summon_clone();
    }
    return 0;
}

/* EXE f9ec3: vampire bat -- drains blood while swallowing (hook 3), reverts to vampire (hook 0) */
int vampire_bat_hook(int when)
{
    int dmg;

    if (when == 3) {
        dmg = d(2, 4);
        u_hp -= dmg;
        redraw_flags |= REDRAW_HP;
        monnam("%s%s drains your blood!", mtmp);
    } else if (when == 0) {
        if (rn2(20) != 0 || mtmp == u_stuck)
            return 0;
        mtmp->data = &mon[6][2];           /* vampire template, DS:2566 */
        mtmp->mdat = mon[6][2];
        m6_redisplay(mtmp);
    }
    return 0;
}

/* EXE f9f46: attack effect -- bite and hold */
int bite_hold_effect(void)
{
    int dmg;
    if (rn2(2) == 0) {
        dmg = d(2, 4);
        u_hp -= dmg;
        redraw_flags |= REDRAW_HP;
        monnam("%s%s bites you!", mtmp);
        u_stuck = mtmp;
    }
    return 0;
}

/* EXE f9f8d: shopkeeper -- gold + pack at creation (hook 2), behaviour (hook 0),
 * where to stand (hook 5).  Hook 5 returns a cell. */
int shopkeeper_hook(int when)
{
    pos_t door, p;

    if (when != 5) {
        if (when == 2) {
            give_random_object();
            mtmp->mw1c = d(dlevel, 1500) + 3000;
        } else if (when == 0) {
            if (((mtmp->mb5 & MB5_KIND_MASK) >> 2) != 0)
                return 0;
            if (rn2(3) != 0)
                m6_zap_ray(4);
            maybe_summon_clone();
            if (rn2(3) == 0) {
                p = mtmp->mpos;
                m6_relocate_near(mtmp);
                if (levl[p].scrsym == (unsigned char)mtmp->mdat.mlet)
                    m6_erase_glyph(p);
            }
        }
        return 0;
    }
    /* hook 5 */
    if (((mtmp->mb5 & MB5_KIND_MASK) >> 2) != KIND_SHOPKEEPER)
        return m_goal();
    door = shk_pos;
    if (gv_477e != 0)
        return door;
    if (levl[door + 24].scrsym == DOOR_GLYPH) return door + 24;
    if (levl[door - 22].scrsym == DOOR_GLYPH) return door - 22;
    if (levl[door - 24].scrsym == DOOR_GLYPH) return door - 24;
    if (levl[door + 22].scrsym == DOOR_GLYPH) return door + 22;
    if ((levl[door + 24].fl & 7) == 7) return door + 24;
    if ((levl[door - 22].fl & 7) == 7) return door - 22;
    if ((levl[door + 22].fl & 7) == 7) return door + 22;
    if ((levl[door - 24].fl & 7) == 7) return door - 24;
    return door;
}

/* EXE fa15b: shop guard -- hooks 2 (creation) and 0 (turn) */
int guard_hook(int when)
{
    if (when == 2) {
        if (rn2(4) == 0)
            give_random_object();
        archer_hook(2);
    } else if (when == 0) {
        if (rn2(5) == 0)
            m6_zap_ray(0);
        else
            archer_hook(0);
    }
    return 0;
}

/* EXE fa1b0: attack effect -- entangle you */
int entangle_effect(void)
{
    if (u_stuck == NULL) {
        monnam("%s%s has entangled you!", mtmp);
        u_stuck = mtmp;
    }
    return 0;
}

/* ======================================================================== */
/* shared helpers (not in the attk_tab)                                       */

/* EXE fa1d5: bow-and-arrow user.  hook 2: gets a bow and arrows; hook 0: shoots
 * if you are in line (and not adjacent) and the monster is the first one on the line */
static void archer_hook(int when)
{
    struct obj *bow, *arrows, *o;
    struct monst *first;
    pos_t scanend;
    int dir, spe, tlev, hit;

    if (when == 2) {
        /* DS:1b68: ')' otyp 11 (bow), quantity 1 */
        o = new_inv_obj(')', 11, 1);
        if (rn2(10) == 0)
            random_enchant(o);
        minvent_push(mtmp, o);
        /* DS:1b70: ')' otyp 0 (arrow), quantity 5 */
        o = new_inv_obj(')', 0, 5);
        if (rn2(7) == 0)
            random_enchant(o);
        minvent_push(mtmp, o);
    } else if (when == 0) {
        if (m6_dir_to_you(1) != 0)
            return;                        /* adjacent: melee instead */
        dir = m6_dir_to_you(10);
        if (dir == 0)
            return;
        first = bhit(-dir, 10, &scanend);
        if (mtmp != first)
            return;
        for (bow = minvent_get(mtmp); bow != NULL; bow = bow->nobj)
            if (bow->olet == ')' && bow->otyp == 11)
                break;
        if (bow == NULL)
            return;
        for (arrows = minvent_get(mtmp); arrows != NULL; arrows = arrows->nobj)
            if (arrows->olet == ')' && arrows->otyp == 0)
                break;
        if (arrows == NULL)
            return;
        if (OBJ_LOW6(arrows) > 1)
            arrows = PTRCAST(struct obj *, splitobj(arrows));   /* EXE f5222: split one arrow off the stack */
        minvent_remove(mtmp, arrows);
        spe = obj_spe(bow) + obj_spe(arrows);
        m6_nomul(0);
        tlev = spe + mtmp->mdat.mhd;
        hit = mhitu_roll(tlev, spe + rnd(6), 0);   /* EXE f3d9e: does the missile hit you? (applies damage) */
        if (hit == 0) {
            monnam("%s%s's arrow missed you.", mtmp);
            addobj(arrows, &fobj, u_pos);     /* arrow lands on the floor list at your feet */
            if (u_invisible != 0)
                m6_show_glyph(u_pos, arrows->olet);
        } else {
            monnam("%s%s shot you!", mtmp);
            if (u_hp < 1)
                killer = mtmp->mdat.mname;
            free(arrows);
        }
    }
}

/* EXE fa448: stop being a hidden/bump monster and engulf you */
static void engulf_you(void)
{
    mtmp->mdat.mflags &= (unsigned short)~MF_BUMP_HOOK;
    mtmp->mb4 &= ~(MB4_HIDING | MB4_INVIS);
    justswld("%s%s engulfs you!");
}

/* EXE fa478: make one random object and put it into the monster's pack */
static void give_random_object(void)
{
    struct obj *oldinv, *first, *next;

    mkobj(0);                            /* EXE fcdee: create an object; it is linked at the head of the floor list */
    oldinv = minvent_get(mtmp);
    first = FLOOR_OBJ_HEAD();
    minvent_set(mtmp, first);
    next = first->nobj;
    first->nobj = oldinv;
    SET_FLOOR_OBJ_HEAD(next);
}

/* EXE fa4a7: 1 in 10 (and you are within 3): spawn a copy of this monster
 * next to you and make this one dormant */
static void maybe_summon_clone(void)
{
    if (rn2(10) == 0) {
        if (m6_dir_to_you(3) != 0) {
            set_mode(mtmp, MODE_DORMANT);
            makemon(mtmp->data);
            m6_relocate_near(fmon);
        }
    }
}

/* EXE fa4f9: put a hiding monster (mimic) at a random room door, or at a random
 * gold pile.  `force_door` != 0 forces the door branch. */
static void place_hidden_mimic(int force_door)
{
    struct room *rm;
    int *first, *dp, *scan_end;
    int count, idx;
    struct obj *g;

    if (xdnstair != 0 && (force_door != 0 || rn2(2) != 0)) {
        rm = &rooms[rn2(nroom)];
        /* room.w[0..] (EXE rooms+8, 6 words scanned) holds door cells, 0-terminated.
         * struct room is all ints, so index it as an int array from lx. */
        first = &rm->lx + 4;
        scan_end = first + 6;
        for (dp = first; *dp != 0 && dp < scan_end; dp++)
            ;
        dp--;
        if (dp != first) {
            idx = rn2((int)(dp - first));   /* never selects the last door (as in the EXE) */
            dp = first + idx;
        }
        if (m6_m_at((pos_t)*dp) == NULL)
            mtmp->mpos = (pos_t)*dp;
        else
            place_hidden_mimic(0);
        return;
    }
    count = 0;
    for (g = GOLD_LIST_HEAD(); g != NULL; g = g->nobj)
        count++;
    if (count == 0) {
        if (xdnstair != 0)
            place_hidden_mimic(1);
        return;
    }
    count = rn2(count);
    g = GOLD_LIST_HEAD();
    for (; g != NULL && count != 0; count--)
        g = g->nobj;
    if (m6_m_at(g->opos) == NULL) {
        mtmp->mpos = g->opos;
        return;
    }
    place_hidden_mimic(0);
}

/* ======================================================================== */
/* EXE offset -> handler (attk_tab holds EXE code offsets)                     */

mattk_fn_t mattk_fn_from_code(unsigned short code)
{
    switch (code) {
    case 0x9049: return (mattk_fn_t)(anyfn_t)pickpocket_init;
    case 0x9069: return (mattk_fn_t)(anyfn_t)steal_gold_effect;
    case 0x9112: return (mattk_fn_t)(anyfn_t)acid_blob_hook;
    case 0x9200: return (mattk_fn_t)(anyfn_t)evil_eye_hook;
    case 0x92bf: return (mattk_fn_t)(anyfn_t)purr_paralyze_effect;
    case 0x9305: return (mattk_fn_t)(anyfn_t)orc_archer_hook;
    case 0x933d: return (mattk_fn_t)(anyfn_t)yellow_light_effect;
    case 0x938f: return (mattk_fn_t)(anyfn_t)weaken_effect;
    case 0x93da: return (mattk_fn_t)(anyfn_t)steal_object_effect;
    case 0x9421: return (mattk_fn_t)(anyfn_t)stalactoid_hook;
    case 0x94fc: return (mattk_fn_t)(anyfn_t)shock_effect;
    case 0x953d: return (mattk_fn_t)(anyfn_t)blob_split_hook;
    case 0x959c: return (mattk_fn_t)(anyfn_t)digest_effect;
    case 0x95b2: return (mattk_fn_t)(anyfn_t)swallow_effect;
    case 0x95c0: return (mattk_fn_t)(anyfn_t)centaur_hook;
    case 0x95cd: return (mattk_fn_t)(anyfn_t)cockatrice_self_stone;
    case 0x9600: return (mattk_fn_t)(anyfn_t)cockatrice_touch_effect;
    case 0x96c1: return (mattk_fn_t)(anyfn_t)ghost_hook;
    case 0x979f: return (mattk_fn_t)(anyfn_t)touch_paralyze_effect;
    case 0x97ec: return (mattk_fn_t)(anyfn_t)bee_sting_effect;
    case 0x980d: return (mattk_fn_t)(anyfn_t)viper_bite_effect;
    case 0x982e: return (mattk_fn_t)(anyfn_t)ice_ball_explode_effect;
    case 0x98b9: return (mattk_fn_t)(anyfn_t)crush_effect;
    case 0x98e4: return (mattk_fn_t)(anyfn_t)grab_effect;
    case 0x9925: return (mattk_fn_t)(anyfn_t)rust_effect;
    case 0x9947: return (mattk_fn_t)(anyfn_t)teleporter_hook;
    case 0x99a9: return (mattk_fn_t)(anyfn_t)level_change_effect;
    case 0x99c4: return (mattk_fn_t)(anyfn_t)mimic_hook;
    case 0x9a46: return (mattk_fn_t)(anyfn_t)xerp_hook;
    case 0x9a66: return (mattk_fn_t)(anyfn_t)phase_shifter_hook;
    case 0x9b16: return (mattk_fn_t)(anyfn_t)vampire_hook;
    case 0x9b6f: return (mattk_fn_t)(anyfn_t)drain_level_effect;
    case 0x9b8f: return (mattk_fn_t)(anyfn_t)chameleon_hook;
    case 0x9bdd: return (mattk_fn_t)(anyfn_t)dragon_hook;
    case 0x9c2d: return (mattk_fn_t)(anyfn_t)energar_hook;
    case 0x9cb5: return (mattk_fn_t)(anyfn_t)shock_paralyze_effect;
    case 0x9cef: return (mattk_fn_t)(anyfn_t)floor_fiend_hook;
    case 0x9d49: return (mattk_fn_t)(anyfn_t)engulf_effect;
    case 0x9d51: return (mattk_fn_t)(anyfn_t)argus_hook;
    case 0x9e42: return (mattk_fn_t)(anyfn_t)worm_hook;
    case 0x9e84: return (mattk_fn_t)(anyfn_t)swallow_effect2;
    case 0x9e92: return (mattk_fn_t)(anyfn_t)demon_hook;
    case 0x9ec3: return (mattk_fn_t)(anyfn_t)vampire_bat_hook;
    case 0x9f46: return (mattk_fn_t)(anyfn_t)bite_hold_effect;
    case 0x9f8d: return (mattk_fn_t)(anyfn_t)shopkeeper_hook;
    case 0xa15b: return (mattk_fn_t)(anyfn_t)guard_hook;
    case 0xa1b0: return (mattk_fn_t)(anyfn_t)entangle_effect;
    case 0xa478: return (mattk_fn_t)(anyfn_t)give_object_hook;
    /* NB: attk_tab[0..3] = 0xb839,0xb93c,0xba2e,0xb492 are the room-timer functions (m7),
     * not monster hooks; they are deliberately not mapped. */
    default:     return NULL;
    }
}

/* the handler word stored just before m->mdat.attk in attk_tab (0 if none/data) */
mattk_fn_t mattk_hook_of(const struct monst *m)
{
    unsigned idx = ((unsigned)m->mdat.attk - 2u - 0x1fa4u) / 2u;
    if (m->mdat.attk < 0x1fa6u || idx >= 152u)
        return NULL;
    return mattk_fn_from_code(attk_tab[idx]);
}

/* EXE fa478 as a table entry (robber, troll: gets a random object at creation) */
int give_object_hook(int when)
{
    (void)when;
    give_random_object();
    return 0;
}
