/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.mattk.c -- monster special-attack / hook handlers.
 *
 * EXE code range 0x9049..0xa665.  Reconstructed from analysis/decomp.c.
 *
 * Every monster template (the tables at the end of this file) has an attack list (`attacks`) and, for some
 * monsters, a special function (`hook`).  Whether the hook is called, and when, is controlled by bits of
 * permonst.mflags (the private copy in monst.mdat.mflags):
 *
 *      0x04  hook(0) once per turn from dochug (when mattr bit 0x20 clear)
 *      0x08  hook(1) when you bump into / attack the monster (domove)
 *      0x10  hook(2) once at creation (makemon);  also hook(0) from newcham
 *      0x20  hook(3) every turn while the monster has engulfed you (u_stuck)
 *      0x40  hook(4) broadcast event for all visible monsters (dochug case 1)
 *      0x80  hook(5) "where do you want to go?" -- returns a goal position
 *
 * The other functions here (steal_gold_effect, purr_paralyze_effect, shock_effect ...) are *attack effects*
 * named in the attack lists, run when the attack hits.  Hooks and effects are all `int f(int)`.
 *
 * The monster's attribute and mode bytes (monst.mattr, monst.mmode) are described by the MATTR_*, MSPEED_*, MMODE_* and
 * MSTAT_* names in hack.h.
 *
 * Positions are pos_t indices (see hack.h), so DS-address arithmetic in the
 * EXE ("+0x30" == "+24 cells") is written in cell units.
 */
#include <stdint.h>
#include "hack.h"
#include "hack.cmd.h"
#include "hack.obj.h"
#include "hack.misc.h"
#include "hack.lev.h"
#include "hack.mon.h"
#include "hack.mattk.h"
#include "hack.inv.h"
#include "hack.pri.h"

/* functions used before their definition below */
static int give_object_hook(int when);

/* globals used under descriptive names (offsets from names.tsv / decomp) */

/* the weapon names printed by "Your %s corrodes!" -- DS:3108 pointer table,
 * indexed by obj.otyp for weapons (olet ')') */
static const char *const weapon_name[14] = {
    "arrow", "sling bullet", "crossbow bolt", "dart", "mace", "axe", "flail",
    "long sword", "two handed sword", "dagger", "spear", "bow", "sling", "crossbow"
};

/* ------------------------------------------------------------------------ */
/* small helpers                                                              */

static void set_mode(struct monst *m, int mode)
{
    m->mmode = (unsigned char)((m->mmode & ~MMODE_MSTAT_MASK) | mode);
}

/* subtract damage from your hit points, flag the status line */
static void hurt_you(int dmg)
{
    u_hp -= dmg;
    redraw_flags |= REDRAW_HP;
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

static void random_enchant(struct obj *o)  /* ofl = (ofl & OF_NOSPE) | (rn2(7)-3) << OBJ_SPE_SHIFT */
{
    int e;
    o->ofl &= OF_NOSPE;
    e = rn1(7, -3);
    o->ofl = (unsigned short)(o->ofl | (((unsigned)e << OBJ_SPE_SHIFT) & 0xffff));
}

static void minvent_push(struct monst *m, struct obj *o)
{
    o->nobj = m->minvent;
    m->minvent = o;
}

/* remove `o` from the monster's inventory chain (EXE f560) */
static void minvent_remove(struct monst *m, struct obj *o)
{
    struct obj *p = m->minvent;
    if (p == o) {
        m->minvent = o->nobj;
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
static int pickpocket_init(int when UNUSED)
{
    mtmp->mgold = d(dlevel, 35) + 1;
    return 0;
}

/* EXE f9069: attack effect -- steal some gold, then teleport away */
static int steal_gold_effect(int unused_when UNUSED)
{
    unsigned amount;

    if (u_gold != 0) {
        if (rn2(2) == 0) {
            amount = (unsigned)rnd((int)u_gold);
            if ((short)amount < 200) {            /* a 16-bit signed test, as in the EXE */
                amount = 200;
                if (u_gold < 200)
                    amount = u_gold;
            }
            u_gold -= amount;
            mtmp->mgold += (int)amount;
            if (score_get() > (long)(int)amount)      /* EXE long compare via f819 */
                score_add(-(long)(int)amount);
            redraw_flags |= REDRAW_GOLD;
            rloc(mtmp);
            set_mode(mtmp, MSTAT_FLEE);
            pline("Your purse feels lighter.");
        }
    }
    return 0;
}

/* EXE f9112: acid blob -- passive acid when you hit it (hook 1) */
static int acid_blob_hook(int when UNUSED)
{
    int dmg;

    mtmp->mhp -= 2;
    if (mtmp->mhp < 1) {
        killed(mtmp);
        return 0;
    }
    if (run_mode < RUN_FIGHT)
        monnam("You hit %s%s!", mtmp);
    if (rn2(2) != 0) {
        dmg = rnd(6);
        redraw_flags |= REDRAW_HP;
        u_hp -= dmg;
        if (u_hp < 1)
            killer = mtmp->mdat.mname;
        monnam("You are splashed by %s%s's acid!", mtmp);
        if (run_mode == RUN_FIGHT && u_hp < (u_hpmax >> 2)) {
            pline("You are losing!");
            nomul(0);
        }
    }
    if (rn2(6) == 0 && uwep != NULL && uwep->olet == ')' && OBJ_LOW6(uwep) == 1) {
        pline("Your %s corrodes!", weapon_name[uwep->otyp]);
        obj_enchant_minus(uwep);           /* EXE f336c: spe - 1 */
    }
    return 0;
}

/* EXE f9200: evil eye -- gaze paralyses you (hook 0); reflects on itself (hook 4) */
static int evil_eye_hook(int when)
{
    if (when == 4) {
        if (rn2(3) != 0 || (mtmp->mmode & MMODE_MSTAT_MASK) == MSTAT_FROZ)
            return 0;
        monnam("%s%s transfixes itself.", mtmp);
        set_mode(mtmp, MSTAT_FROZ);
    } else if (when == 0) {
        if ((LEVL(mtmp->mpos).fl & CF_CANSEE) != 0 && multi >= 0 && u_magic_prot == 0) {
            if (rn2(3) == 0) {
                monnam("You are frozen by %s%s's gaze!", mtmp);
                nomul(-rn1(10, 5));
            }
        }
    }
    return 0;
}

/* EXE f92bf: attack effect -- purr paralyses you */
static int purr_paralyze_effect(int unused_when UNUSED)
{
    if (multi >= 0) {
        if (rn2(3) == 0) {
            monnam("%s%s's purr paralyzes you!", mtmp);
            nomul(-rn1(10, 4));
        }
    }
    return 0;
}

/* EXE f9305: orc -- archer (hooks 0, 2; hook 5 = goal position) */
static int orc_archer_hook(int when)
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
static int yellow_light_effect(int unused_when UNUSED)
{
    if ((LEVL(mtmp->mpos).fl & CF_CANSEE) == 0) {
        pline("You hear a funny popping noise.");
    } else {
        show_background(mtmp->mpos);
        pline("A yellow flash blinds you!");
        make_blind(d(4, 12));                 /* EXE f4fcf: start the blindness timer */
    }
    delmon(mtmp);
    return 0;
}

/* EXE f938f: attack effect -- temporary strength loss */
static int weaken_effect(int unused_when UNUSED)
{
    if (u_poison_res == 0) {
        if (rn2(2) == 0) {
            pline("You feel weaker!");
            losestr(1);                    /* EXE f29d3: change strength */
            start_timer(600, timer_losestr, -1, NULL, NULL);   /* restore it in 600 turns */
        }
    }
    return 0;
}

/* EXE f93da: attack effect -- steal an object, then teleport away */
static int steal_object_effect(int unused_when UNUSED)
{
    if (invent != NULL) {
        if (rn2(3) != 0) {
            steal();
            rloc(mtmp);
            set_mode(mtmp, MSTAT_FLEE);
        }
    }
    return 0;
}

/* EXE f9421: stalactoid -- hides on the ceiling (hook 2), drops on you (hook 1) */
static int stalactoid_hook(int when)
{
    int ac, dmg;

    if (when == 2) {
        mtmp->mattr |= (MATTR_SINV | MATTR_INVIS);
        rloc(mtmp);
    } else if (when == 1) {
        ac = u_ac;
        if (rnd(20) < 15 - ac
            && LEVL(mtmp->mpos).scrsym != mtmp->mdat.mlet
            && (mtmp->mattr & MATTR_CANCELLED) == 0) {
            dmg = d(4, 6);
            hurt_you(dmg);
            if (u_hp < 1)
                killer = "falling stalactoid";
            pline("You are impaled by a falling stalactoid!");
        } else {
            pline("You duck a falling stalactoid!");
        }
        mtmp->mattr &= ~(MATTR_SINV | MATTR_INVIS);
        mtmp->mdat.mflags &= (unsigned short)~MF_HOOK_BUMP;
        mon_display(mtmp);
    }
    return 0;
}

/* EXE f94fc: attack effect -- electric shock */
static int shock_effect(int unused_when UNUSED)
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
static int blob_split_hook(int when UNUSED)
{
    struct monst *clone;
    int hd;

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
    mnexto(clone);
    return 0;
}

/* EXE f959c: attack effect -- digest you (damage 5, dies at 6th turn) */
static int digest_effect(int unused_when UNUSED)
{
    youswld("%s%s digests you!", 5, 6);   /* EXE f89e5: engulfed-damage step */
    return 0;
}

/* EXE f95b2: attack effect -- swallow you */
static int swallow_effect(int unused_when UNUSED)
{
    justswld("%s%s swallows you!");        /* EXE f8995: engulf you */
    return 0;
}

/* EXE f95c0: centaur -- archer hook */
static int centaur_hook(int when)
{
    archer_hook(when);
    return 0;
}

/* EXE f95cd: cockatrice -- turns itself to stone (hook 4) */
static int cockatrice_self_stone(int when UNUSED)
{
    if (rn2(2) == 0) {
        monnam("%s%s turns itself to stone.", mtmp);
        killed(mtmp);
    }
    return 0;
}

/* EXE f9600: attack effect -- touch of stoning / "drugged out" effects */
static int cockatrice_touch_effect(int unused_when UNUSED)
{
    if (u_magic_prot == 0) {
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
                start_timer(d(3, 3), NULL, 0, "You slow down.", &u_fast);
                break;
            case 1:
                nomul(-d(4, 2));
                break;
            case 0:
                start_timer(d(4, 4), NULL, 0, "You feel less confused now.", &u_confused);
                break;
            default:
                break;
            }
        }
    }
    return 0;
}

/* EXE f96c1: ghost -- fades in/out (hook 0), moans paralyse you when close */
static int ghost_hook(int when UNUSED)
{
    pos_t p;

    if ((mtmp->mattr & MATTR_INVIS) == 0) {
        if (rn2(10) == 0) {
            mtmp->mattr |= MATTR_INVIS;
            p = mtmp->mpos;
            if (levl[p].scrsym == mtmp->mdat.mlet)
                show_background(p);
            mon_display(mtmp);
        }
    } else {
        if (rn2(2) != 0) {
            mtmp->mattr &= (unsigned char)~MATTR_INVIS;
            if ((LEVL(mtmp->mpos).fl & CF_CANSEE) != 0)
                set_glyph(mtmp->mpos, mtmp->mdat.mlet);
        }
    }
    if (rn2(7) == 0 && u_magic_prot == 0) {
        if (dist_manhattan(u_pos, mtmp->mpos) < 4 && multi >= 0) {
            monnam("%s%s's moans have paralyzed you!", mtmp);
            nomul(-10);
            return 0;
        }
    }
    return 0;
}

/* EXE f979f: attack effect -- touch paralyses you */
static int touch_paralyze_effect(int unused_when UNUSED)
{
    if (rn2(6) == 0 && u_magic_prot == 0 && multi >= 0) {
        monnam("%s%s's touch has paralyzed you!", mtmp);
        nomul(-d(3, 6));
        return 0;
    }
    return 0;
}

/* EXE f97ec: killer bee sting */
static int bee_sting_effect(int unused_when UNUSED)
{
    if (rn2(6) == 0)
        poisoned("bee's sting");
    return 0;
}

/* EXE f980d: viper bite */
static int viper_bite_effect(int unused_when UNUSED)
{
    if (rn2(7) == 0)
        poisoned("viper's bite");
    return 0;
}

/* EXE f982e: ice ball explodes (cold damage) */
static int ice_ball_explode_effect(int unused_when UNUSED)
{
    unsigned lev;
    int dice, dmg;

    monnam("%s%s explodes!", mtmp);
    if (u_fire_cold_res == 0) {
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
    delmon(mtmp);
    return 0;
}

/* EXE f98b9: attack effect -- bear hug */
static int crush_effect(int unused_when UNUSED)
{
    int dmg = d(2, 8);
    u_hp -= dmg;
    redraw_flags |= REDRAW_HP;
    pline("You are being crushed.");
    return 0;
}

/* EXE f98e4: attack effect -- grab you */
static int grab_effect(int unused_when UNUSED)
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
static int rust_effect(int unused_when UNUSED)
{
    if (u_magic_prot == 0) {
        if (rn2(5) == 0)
            rust();
    }
    return 0;
}

/* EXE f9947: teleporter -- teleports itself or hops next to you (hook 0) */
static int teleporter_hook(int when UNUSED)
{
    pos_t oldpos;

    if (rn2(10) != 0)
        return 0;
    if (rn2(4) != 0) {
        rloc(mtmp);
        return 0;
    }
    oldpos = mtmp->mpos;
    mnexto(mtmp);
    if (levl[oldpos].scrsym == mtmp->mdat.mlet)
        show_background(oldpos);
    return 0;
}

/* EXE f99a9: attack effect -- 1 in 5 chance of changing level */
static int level_change_effect(int unused_when UNUSED)
{
    if (rn2(5) == 0)
        losexp();
    return 0;
}

/* EXE f99c4: faker (mimic) -- hides (hook 2), revealed when you touch it (hook 1) */
static int mimic_hook(int when)
{
    if (when == 2) {
        mtmp->mattr |= (MATTR_SINV | MATTR_INVIS);
        place_hidden_mimic(0);
    } else if (when == 1) {
        if ((LEVL(mtmp->mpos).fl & CF_CANSEE) != 0)
            pline("That's a %s!", mtmp->mdat.mname);
        mtmp->mattr &= ~(MATTR_SINV | MATTR_INVIS);
        mtmp->mdat.mflags &= (unsigned short)~MF_HOOK_BUMP;
        u_stuck = mtmp;
        mon_display(mtmp);
    }
    return 0;
}

/* EXE f9a46: xerp -- 2 in 3 chance each turn of using its ranged attack type 0 */
static int xerp_hook(int when UNUSED)
{
    if (rn2(3) != 0)
        m_throw(0);                       /* EXE f88de: monster breath/zap, ray type 0 */
    return 0;
}

/* EXE f9a66: phase shifter -- flickers in and out of sight (hook 0), starts invisible (hook 2) */
static int phase_shifter_hook(int when)
{
    pos_t p;
    unsigned char b4;

    if (when == 2) {
        mtmp->mattr |= MATTR_INVIS;
    } else if (when == 0 && rn2(10) != 0) {
        p = mtmp->mpos;
        b4 = mtmp->mattr;
        if ((b4 & MATTR_INVIS) == 0) {
            b4 = mtmp->mattr;
            mtmp->mattr |= MATTR_INVIS;
            if ((b4 & MATTR_DETECTED) == 0 && u_see_invisible == 0 && (LEVL(p).fl & CF_CANSEE) != 0)
                show_background(p);
        } else {
            mtmp->mattr = (unsigned char)(b4 & ~MATTR_INVIS);
            if ((LEVL(p).fl & CF_CANSEE) != 0)
                set_glyph(p, mtmp->mdat.mlet);
        }
    }
    return 0;
}

/* EXE f9b16: vampire -- gets a random object (hook 2), turns into a vampire bat (hook 0) */
static int vampire_hook(int when)
{
    if (when == 2) {
        give_random_object();
    } else if (when == 0) {
        if (rn2(20) != 0)
            return 0;
        mtmp->data = &mon_extra[0];        /* vampire bat template, DS:2632 */
        mtmp->mdat = mon_extra[0];
        mon_display(mtmp);
    }
    return 0;
}

/* EXE f9b6f: attack effect -- lose 4 hp, 1 in 3 chance of changing level */
static int drain_level_effect(int unused_when UNUSED)
{
    u_hp -= 4;                            /* note: EXE does not set the redraw flag here */
    if (rn2(3) == 0)
        losexp();
    return 0;
}

/* EXE f9b8f: chameleon -- becomes a random monster (hook 2) */
static int chameleon_hook(int when UNUSED)
{
    int lev, idx;

    mtmp->mattr |= MATTR_CHAM;
    lev = rn1(6, 2);
    idx = rn2(7);
    newcham(mtmp, &mon[lev][idx]);        /* EXE f8bfc: change monster form to the template */
    return 0;
}

/* EXE f9bdd: dragon -- 80 hp at creation (hook 2), breath (hook 0), goal (hook 5) */
static int dragon_hook(int when)
{
    if (when == 5)
        return gold_goal();
    if (when == 2) {
        mtmp->mhp = 0x50;
        mtmp->orig_hp = 0x50;
    } else if (when == 0) {
        if (rn2(2) != 0)
            m_throw(1);
    }
    return 0;
}

/* EXE f9c2d: energar -- electrifies a metal weapon you hit it with (hook 1), breath (hook 0) */
static int energar_hook(int when)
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
            nomul(0);
        }
    } else if (when == 0) {
        if (rn2(4) != 0)
            m_throw(5);
    }
    return 0;
}

/* EXE f9cb5: attack effect -- shocks paralyse you */
static int shock_paralyze_effect(int unused_when UNUSED)
{
    if (rn2(3) != 0) {
        monnam("%s%s's shocks have paralyzed you!", mtmp);
        nomul(-rn1(10, 4));
    }
    return 0;
}

/* EXE f9cef: floor fiend -- hooks 3 (crush while swallowed), 2 (hides), 1 (engulfs you) */
static int floor_fiend_hook(int when)
{
    if (when == 3) {
        youswld("%s%s crushes you!", 20 - u_ac, 5);
    } else if (when == 2) {
        mtmp->mattr |= (MATTR_SINV | MATTR_INVIS);
        rloc(mtmp);
    } else if (when == 1) {
        engulf_you();
    }
    return 0;
}

/* EXE f9d49: landshark -- attack effect: engulfs you */
static int engulf_effect(int unused_when UNUSED)
{
    engulf_you();
    return 0;
}

/* EXE f9d51: argus -- flute (hook 0), carries a gem (hook 2) */
static int argus_hook(int when)
{
    struct obj *first;

    if (when == 2) {
        mkobj('*');                      /* EXE fcdee: make an object of class '*' on the floor list */
        first = fobj;          /* move that new object into the monster's pack */
        {
            struct obj *oldinv = mtmp->minvent;
            struct obj *next = first->nobj;
            mtmp->minvent = first;
            first->nobj = oldinv;
            fobj = next;
        }
        set_mode(mtmp, MSTAT_FLEE);
    } else if (when == 0) {
        if ((mtmp->mmode & MMODE_MSTAT_MASK) != MSTAT_FLEE)
            set_mode(mtmp, MSTAT_FLEE);
        if (mon_line_to_you(4) != 0) {
            if (rn2(10) == 0) {
                monnam("%s%s plays its flute and puts you to sleep.", mtmp);
                nomul(rn1(20, 20));     /* sic: positive count in the EXE */
                rloc(mtmp);
                return 0;
            }
        }
        if (mtmp->mhp < (mtmp->orig_hp >> 1)) {
            if (mon_line_to_you(2) != 0) {
                rloc(mtmp);
                return 0;
            }
        }
    }
    return 0;
}

/* EXE f9e42: mega-worm -- digests you while swallowed (hook 3), swallows (hook 1) */
static int worm_hook(int when)
{
    if (when == 3)
        youswld("%s%s digests you!", d(2, 4), 12);
    else if (when == 1)
        justswld("%s%s swallows you!");
    return 0;
}

/* EXE f9e84: attack effect -- swallow you */
static int swallow_effect2(int unused_when UNUSED)
{
    justswld("%s%s swallows you!");
    return 0;
}

/* EXE f9e92: demon -- gets an object (hook 2), summons a fellow demon (hook 0) */
static int demon_hook(int when)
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
static int vampire_bat_hook(int when)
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
        mon_display(mtmp);
    }
    return 0;
}

/* EXE f9f46: attack effect -- bite and hold */
static int bite_hold_effect(int unused_when UNUSED)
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
static int shopkeeper_hook(int when)
{
    pos_t door, p;

    if (when != 5) {
        if (when == 2) {
            give_random_object();
            mtmp->mgold = d(dlevel, 1500) + 3000;
        } else if (when == 0) {
            if (((mtmp->mmode & MMODE_PEACE_MASK) >> MMODE_PEACE_SHIFT) != 0)
                return 0;
            if (rn2(3) != 0)
                m_throw(4);
            maybe_summon_clone();
            if (rn2(3) == 0) {
                p = mtmp->mpos;
                mnexto(mtmp);
                if (levl[p].scrsym == mtmp->mdat.mlet)
                    show_background(p);
            }
        }
        return 0;
    }
    /* hook 5 */
    if ((mtmp->mmode & MMODE_PEACE_MASK) != MMODE_CALM)       /* an angry (or any other) monster just hunts you */
        return m_goal();
    door = shop_door;
    if (shop_bill != 0)
        return door;
    if (levl[door + DIR_SE].scrsym == G_FLOOR) return door + DIR_SE;
    if (levl[door + DIR_SW].scrsym == G_FLOOR) return door + DIR_SW;
    if (levl[door + DIR_NW].scrsym == G_FLOOR) return door + DIR_NW;
    if (levl[door + DIR_NE].scrsym == G_FLOOR) return door + DIR_NE;
    if ((levl[door + DIR_SE].fl & CF_TYPE) == CT_ROOM) return door + DIR_SE;
    if ((levl[door + DIR_SW].fl & CF_TYPE) == CT_ROOM) return door + DIR_SW;
    if ((levl[door + DIR_NE].fl & CF_TYPE) == CT_ROOM) return door + DIR_NE;
    if ((levl[door + DIR_NW].fl & CF_TYPE) == CT_ROOM) return door + DIR_NW;
    return door;
}

/* EXE fa15b: shop guard -- hooks 2 (creation) and 0 (turn) */
static int guard_hook(int when)
{
    if (when == 2) {
        if (rn2(4) == 0)
            give_random_object();
        archer_hook(2);
    } else if (when == 0) {
        if (rn2(5) == 0)
            m_throw(0);
        else
            archer_hook(0);
    }
    return 0;
}

/* EXE fa1b0: attack effect -- entangle you */
static int entangle_effect(int unused_when UNUSED)
{
    if (u_stuck == NULL) {
        monnam("%s%s has entangled you!", mtmp);
        u_stuck = mtmp;
    }
    return 0;
}

/* ======================================================================== */
/* shared helpers (not hooks or effects)                                      */

/* EXE fa1d5: bow-and-arrow user.  hook 2: gets a bow and arrows; hook 0: shoots
 * if you are in line (and not adjacent) and the monster is the first one on the line */
static void archer_hook(int when)
{
    struct obj *bow, *arrows, *o;
    struct monst *first;
    pos_t scanend;
    int dir, spe, tlev, hit;

    if (when == 2) {
        /* DS:1b68: a bow, quantity 1 */
        o = new_inv_obj(')', WP_BOW, 1);
        if (rn2(10) == 0)
            random_enchant(o);
        minvent_push(mtmp, o);
        /* DS:1b70: arrows, quantity 5 */
        o = new_inv_obj(')', WP_ARROW, 5);
        if (rn2(7) == 0)
            random_enchant(o);
        minvent_push(mtmp, o);
    } else if (when == 0) {
        if (mon_line_to_you(1) != 0)
            return;                        /* adjacent: melee instead */
        dir = mon_line_to_you(10);
        if (dir == 0)
            return;
        first = bhit(-dir, 10, &scanend);
        if (mtmp != first)
            return;
        for (bow = mtmp->minvent; bow != NULL; bow = bow->nobj)
            if (bow->olet == ')' && bow->otyp == WP_BOW)
                break;
        if (bow == NULL)
            return;
        for (arrows = mtmp->minvent; arrows != NULL; arrows = arrows->nobj)
            if (arrows->olet == ')' && arrows->otyp == WP_ARROW)
                break;
        if (arrows == NULL)
            return;
        if (OBJ_LOW6(arrows) > 1)
            arrows = splitobj(arrows);   /* EXE f5222: split one arrow off the stack */
        minvent_remove(mtmp, arrows);
        spe = obj_spe(bow) + obj_spe(arrows);
        nomul(0);
        tlev = spe + mtmp->mdat.mhd;
        hit = mhitu_roll(tlev, spe + rnd(6), 0);   /* EXE f3d9e: does the missile hit you? (applies damage) */
        if (hit == 0) {
            monnam("%s%s's arrow missed you.", mtmp);
            addobj(arrows, &fobj, u_pos);     /* arrow lands on the floor list at your feet; it may merge into a stack and be freed */
            if (u_invisible != 0)
                set_glyph(u_pos, ')');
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
    mtmp->mdat.mflags &= (unsigned short)~MF_HOOK_BUMP;
    mtmp->mattr &= ~(MATTR_SINV | MATTR_INVIS);
    justswld("%s%s engulfs you!");
}

/* EXE fa478: make one random object and put it into the monster's pack */
static void give_random_object(void)
{
    struct obj *oldinv, *first, *next;

    mkobj(0);                            /* EXE fcdee: create an object; it is linked at the head of the floor list */
    oldinv = mtmp->minvent;
    first = fobj;
    mtmp->minvent = first;
    next = first->nobj;
    first->nobj = oldinv;
    fobj = next;
}

/* EXE fa4a7: 1 in 10 (and you are within 3): spawn a copy of this monster
 * next to you and make this one dormant */
static void maybe_summon_clone(void)
{
    if (rn2(10) == 0) {
        if (mon_line_to_you(3) != 0) {
            set_mode(mtmp, MSTAT_SLEEP);
            makemon(mtmp->data);
            mnexto(fmon);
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
    struct gold *g;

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
        if (mon_at(*dp) == NULL)
            mtmp->mpos = *dp;
        else
            place_hidden_mimic(0);
        return;
    }
    count = 0;
    for (g = fgold; g != NULL; g = g->ngold)
        count++;
    if (count == 0) {
        if (xdnstair != 0)
            place_hidden_mimic(1);
        return;
    }
    count = rn2(count);
    g = fgold;
    for (; g != NULL && count != 0; count--)
        g = g->ngold;
    if (g == NULL)                                   /* cannot happen: count < the length of the list */
        return;
    if (mon_at(g->gpos) == NULL) {
        mtmp->mpos = g->gpos;
        return;
    }
    if (xdnstair == 0) {                             /* the maze: no doors to try, so some gold must be free (the EXE recurses for ever) */
        for (g = fgold; g != NULL && mon_at(g->gpos) != NULL; g = g->ngold)
            ;
        if (g == NULL)
            return;
    }
    place_hidden_mimic(0);
}

/* EXE fa478 as a table entry (robber, troll: gets a random object at creation) */
static int give_object_hook(int when UNUSED)
{
    give_random_object();
    return 0;
}

/* ======================================================================== */
/* The monster templates and their attack lists.                              */
/* ======================================================================== */
/* mon[level][i]: name, letter, hit dice, speed, armour class, attacks, hook, mflags, experience.  The attack
 * lists, hooks and effects were EXE code offsets in a word table; here they are the functions themselves.
 * An entry with AT_MORE_IF_HIT goes on to the entries after it only if hit_flag is set. */

static const struct attack bat_attacks[] = {
    {1, 4, 0, NULL},
};

static const struct attack lizard_attacks[] = {
    {1, 6, 0, NULL},
};

static const struct attack goblin_attacks[] = {
    {1, 8, 0, NULL},
};

static const struct attack jackal_attacks[] = {
    {1, 2, 0, NULL},
};

static const struct attack kobold_attacks[] = {
    {1, 4, 0, NULL},
};

static const struct attack pickpocket_attacks[] = {
    {1, 5, AT_EFFECT_HIT, steal_gold_effect},
};

static const struct attack giant_rat_attacks[] = {
    {1, 3, 0, NULL},
};

static const struct attack acid_blob_attacks[] = {
    {0, 0, 0, NULL},
};

static const struct attack evil_eye_attacks[] = {
    {0, 0, 0, NULL},
};

static const struct attack hurkle_attacks[] = {
    {1, 3, AT_EFFECT_HIT, purr_paralyze_effect},
};

static const struct attack neevil_attacks[] = {
    {1, 6, 0, NULL},
};

static const struct attack orc_attacks[] = {
    {1, 8, 0, NULL},
};

static const struct attack yellow_light_attacks[] = {
    {0, 0, 0, NULL},
};

static const struct attack zombie_attacks[] = {
    {1, 6, AT_MORE, NULL},
    {1, 6, 0, NULL},
};

static const struct attack giant_ant_attacks[] = {
    {1, 6, AT_EFFECT_HIT, weaken_effect},
};

static const struct attack fog_cloud_attacks[] = {
    {1, 6, 0, NULL},
};

static const struct attack robber_attacks[] = {
    {1, 4, AT_EFFECT_HIT, steal_object_effect},
};

static const struct attack stalactoid_attacks[] = {
    {2, 6, 0, NULL},
};

static const struct attack queevolt_attacks[] = {
    {1, 3, AT_MORE, NULL},
    {1, 1, AT_MORE | AT_SETHIT, NULL},
    {1, 1, AT_SETHIT | AT_EFFECT_IFHIT, shock_effect},
};

static const struct attack quivering_blob_attacks[] = {
    {1, 8, 0, NULL},
};

static const struct attack grabber_attacks[] = {
    {1, 4, AT_EFFECT_HIT, swallow_effect},
};

static const struct attack nepto_attacks[] = {
    {3, 4, 0, NULL},
};

static const struct attack centaur_attacks[] = {
    {1, 6, AT_MORE, NULL},
    {1, 6, 0, NULL},
};

static const struct attack cockatrice_attacks[] = {
    {1, 3, AT_EFFECT_HIT, cockatrice_touch_effect},
};

static const struct attack ghost_attacks[] = {
    {2, 4, AT_EFFECT_HIT, touch_paralyze_effect},
};

static const struct attack jaguar_attacks[] = {
    {1, 8, AT_MORE, NULL},
    {1, 3, AT_MORE | AT_SETHIT, NULL},
    {1, 3, AT_CLRHIT | AT_MORE_IF_HIT, NULL},
    {1, 4, AT_MORE, NULL},
    {1, 4, 0, NULL},
};

static const struct attack killer_bee_attacks[] = {
    {3, 4, AT_MORE, NULL},
    {1, 4, AT_EFFECT_HIT, bee_sting_effect},
};

static const struct attack viper_attacks[] = {
    {1, 6, AT_EFFECT_HIT, viper_bite_effect},
};

static const struct attack ice_ball_attacks[] = {
    {0, 0, 0, NULL},
};

static const struct attack giant_bear_attacks[] = {
    {2, 6, AT_MORE, NULL},
    {1, 6, AT_MORE | AT_SETHIT, NULL},
    {1, 6, AT_CLRHIT | AT_EFFECT_IFHIT, grab_effect},
};

static const struct attack oxidizer_attacks[] = {
    {0, 1, AT_MORE | AT_SETHIT, NULL},
    {0, 1, AT_MORE | AT_SETHIT, NULL},
    {0, 1, AT_SETHIT | AT_EFFECT_IFHIT, rust_effect},
};

static const struct attack unox_attacks[] = {
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 4, 0, NULL},
};

static const struct attack teleporter_attacks[] = {
    {1, 8, 0, NULL},
};

static const struct attack wraith_attacks[] = {
    {1, 6, AT_EFFECT_HIT, level_change_effect},
};

static const struct attack snowman_attacks[] = {
    {1, 6, AT_MORE, NULL},
    {1, 6, 0, NULL},
};

static const struct attack octopus_attacks[] = {
    {1, 4, AT_MORE | AT_SETHIT, NULL},
    {1, 4, AT_MORE | AT_SETHIT, NULL},
    {1, 4, AT_MORE | AT_SETHIT, NULL},
    {1, 4, AT_MORE | AT_SETHIT, NULL},
    {1, 4, AT_MORE | AT_SETHIT, NULL},
    {1, 12, AT_EFFECT_IFHIT, entangle_effect},
};

static const struct attack xyloman_attacks[] = {
    {3, 6, 0, NULL},
};

static const struct attack faker_attacks[] = {
    {3, 4, 0, NULL},
};

static const struct attack minotaur_attacks[] = {
    {2, 8, 0, NULL},
};

static const struct attack troll_attacks[] = {
    {2, 6, AT_MORE, NULL},
    {1, 6, AT_MORE, NULL},
    {1, 6, 0, NULL},
};

static const struct attack ugod_attacks[] = {
    {1, 10, 0, NULL},
};

static const struct attack xerp_attacks[] = {
    {2, 4, 0, NULL},
};

static const struct attack phase_shifter_attacks[] = {
    {4, 4, 0, NULL},
};

static const struct attack hydra_attacks[] = {
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, 0, NULL},
};

static const struct attack vampire_attacks[] = {
    {1, 6, AT_EFFECT_HIT, drain_level_effect},
};

static const struct attack wumpus_attacks[] = {
    {3, 7, 0, NULL},
};

static const struct attack rock_lobster_attacks[] = {
    {2, 8, AT_MORE, NULL},
    {2, 8, 0, NULL},
};

static const struct attack zelomp_attacks[] = {
    {3, 6, 0, NULL},
};

static const struct attack chameleon_attacks[] = {
    {4, 2, 0, NULL},
};

static const struct attack dragon_attacks[] = {
    {3, 8, AT_MORE, NULL},
    {1, 8, AT_MORE, NULL},
    {1, 8, 0, NULL},
};

static const struct attack energar_attacks[] = {
    {3, 6, AT_EFFECT_HIT, shock_paralyze_effect},
};

static const struct attack floor_fiend_attacks[] = {
    {3, 8, AT_EFFECT_HIT, engulf_effect},
};

static const struct attack landshark_attacks[] = {
    {4, 10, 0, NULL},
};

static const struct attack argus_attacks[] = {
    {2, 10, AT_MORE, NULL},
    {2, 6, AT_MORE, NULL},
    {2, 6, 0, NULL},
};

static const struct attack mega_worm_attacks[] = {
    {3, 10, AT_EFFECT_HIT, swallow_effect2},
};

static const struct attack demon_attacks[] = {
    {1, 4, AT_MORE, NULL},
    {2, 6, AT_MORE, NULL},
    {2, 6, AT_MORE, NULL},
    {1, 4, AT_MORE, NULL},
    {1, 4, 0, NULL},
};

static const struct attack vampire_bat_attacks[] = {
    {1, 6, AT_EFFECT_HIT, bite_hold_effect},
};

static const struct attack shopkeep_attacks[] = {
    {2, 12, 0, NULL},
};

static const struct attack guard_attacks[] = {
    {1, 10, 0, NULL},
};

struct permonst mon[8][7] = {
  {
    {"bat", 0x62, 0, 40, 2, bat_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY, 1},  /* 'b' */
    {"lizard", 0x6c, 1, 12, 5, lizard_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY, 2},  /* 'l' */
    {"goblin", 0x67, 1, 13, 4, goblin_attacks, NULL, MF_LIKES_MAGIC | MF_COLD_HEAVY | MF_FIRE_HEAVY, 2},  /* 'g' */
    {"jackal", 0x6a, 0, 20, 3, jackal_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY, 1},  /* 'j' */
    {"kobold", 0x6b, 1, 8, 3, kobold_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY, 1},  /* 'k' */
    {"pickpocket", 0x70, 1, 25, 2, pickpocket_attacks, pickpocket_init,
        MF_LIKES_MAGIC | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY, 2},  /* 'p' */
    {"giant rat", 0x72, 0, 20, 3, giant_rat_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY, 1},  /* 'r' */
  },
  {
    {"acid blob", 0x61, 2, 3, 2, acid_blob_attacks, acid_blob_hook,
        MF_HOOK_BUMP | MF_COLD_HEAVY | MF_FIRE_HEAVY, 13},  /* 'a' */
    {"evil eye", 0x65, 2, 1, 1, evil_eye_attacks, evil_eye_hook,
        MF_HOOK_TURN | MF_HOOK_EVENT | MF_COLD_HEAVY | MF_FIRE_HEAVY, 5},  /* 'e' */
    {"hurkle", 0x68, 2, 8, 4, hurkle_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY, 5},  /* 'h' */
    {"neevil", 0x6e, 2, 10, 8, neevil_attacks, NULL, MF_LIKES_MAGIC, 15},  /* 'n' */
    {"orc", 0x6f, 2, 14, 4, orc_attacks, orc_archer_hook,
        MF_LIKES_MAGIC | MF_HOOK_TURN | MF_HOOK_CREATE | MF_HOOK_GOAL | MF_COLD_HEAVY | MF_FIRE_HEAVY, 5},  /* 'o' */
    {"yellow light", 0x79, 3, 22, 10, yellow_light_attacks, yellow_light_effect,
        MF_HOOK_BUMP | MF_COLD_HEAVY | MF_FIRE_HEAVY, 24},  /* 'y' */
    {"zombie", 0x7a, 2, 10, 2, zombie_attacks, NULL, MF_FIRE_HEAVY | MF_UNDEAD, 5},  /* 'z' */
  },
  {
    {"giant ant", 0x41, 3, 28, 7, giant_ant_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY, 22},  /* 'A' */
    {"fog cloud", 0x66, 3, 8, 10, fog_cloud_attacks, NULL, MF_COLD_LIGHT, 24},  /* 'f' */
    {"robber", 0x52, 3, 21, 1, robber_attacks, give_object_hook,
        MF_LIKES_MAGIC | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY, 10},  /* 'R' */
    {"stalactoid", 0x73, 3, 1, 7, stalactoid_attacks, stalactoid_hook,
        MF_HOOK_BUMP | MF_HOOK_CREATE | MF_COLD_LIGHT | MF_FIRE_LIGHT, 10},  /* 's' */
    {"queevolt", 0x71, 3, 23, 7, queevolt_attacks, NULL, MF_LIKES_MAGIC | MF_REGEN | MF_COLD_HEAVY, 10},  /* 'q' */
    {"quivering blob", 0x51, 3, 1, 2, quivering_blob_attacks, blob_split_hook,
        MF_HOOK_BUMP | MF_COLD_HEAVY | MF_FIRE_HEAVY, 10},  /* 'Q' */
    {"grabber", 0x47, 3, 1, 3, grabber_attacks, digest_effect,
        MF_HOOK_SWALLOW | MF_COLD_HEAVY | MF_FIRE_HEAVY, 10},  /* 'G' */
  },
  {
    {"nepto", 0x4e, 4, 10, 6, nepto_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 17},  /* 'N' */
    {"centaur", 0x63, 4, 30, 6, centaur_attacks, centaur_hook,
        MF_LIKES_MAGIC | MF_HOOK_TURN | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 17},  /* 'c' */
    {"cockatrice", 0x43, 4, 12, 4, cockatrice_attacks, cockatrice_self_stone,
        MF_LIKES_MAGIC | MF_HOOK_EVENT | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 33},  /* 'C' */
    {"ghost", 0x27, 4, 6, 2, ghost_attacks, ghost_hook, MF_HOOK_TURN | MF_FIRE_HEAVY | MF_UNDEAD, 17},  /* ''' */
    {"jaguar", 0x4a, 4, 26, 4, jaguar_attacks, NULL, MF_LIKES_FOOD | MF_COLD_HEAVY | MF_FIRE_HEAVY, 17},  /* 'J' */
    {"killer bee", 0x4b, 4, 6, 6, killer_bee_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY, 17},  /* 'K' */
    {"viper", 0x76, 4, 28, 7, viper_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 17},  /* 'v' */
  },
  {
    {"ice ball", 0x69, 2, 21, 6, ice_ball_attacks, ice_ball_explode_effect,
        MF_HOOK_BUMP | MF_FIRE_LIGHT | MF_FIRE_HEAVY, 50},  /* 'i' */
    {"giant bear", 0x42, 5, 20, 5, giant_bear_attacks, crush_effect,
        MF_LIKES_FOOD | MF_HOOK_SWALLOW | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 26},  /* 'B' */
    {"oxidizer", 0x4f, 5, 33, 7, oxidizer_attacks, NULL, MF_LIKES_ARMOR | MF_COLD_HEAVY | MF_FIRE_HEAVY, 46},  /* 'O' */
    {"unox", 0x75, 5, 20, 7, unox_attacks, NULL,
        MF_LIKES_FOOD | MF_REGEN | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 46},  /* 'u' */
    {"teleporter", 0x74, 5, 3, 5, teleporter_attacks, teleporter_hook,
        MF_LIKES_MAGIC | MF_HOOK_TURN | MF_COLD_HEAVY | MF_FIRE_HEAVY, 26},  /* 't' */
    {"wraith", 0x77, 5, 19, 5, wraith_attacks, NULL, MF_FIRE_HEAVY | MF_UNDEAD, 46},  /* 'w' */
    {"snowman", 0x53, 5, 22, 4, snowman_attacks, NULL,
        MF_LIKES_FOOD | MF_FIRE_LIGHT | MF_FIRE_HEAVY | MF_LARGE, 26},  /* 'S' */
  },
  {
    {"octopus", 0x30, 6, 27, 6, octopus_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 37},  /* '0' */
    {"xyloman", 0x78, 6, 35, 6, xyloman_attacks, NULL,
        MF_LIKES_MAGIC | MF_COLD_LIGHT | MF_FIRE_LIGHT | MF_FIRE_HEAVY | MF_LARGE, 37},  /* 'x' */
    {"faker", 0x46, 7, 3, 3, faker_attacks, mimic_hook,
        MF_HOOK_BUMP | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY, 100},  /* 'F' */
    {"minotaur", 0x6d, 6, 20, 4, minotaur_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 37},  /* 'm' */
    {"troll", 0x54, 7, 20, 6, troll_attacks, give_object_hook,
        MF_LIKES_MAGIC | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 128},  /* 'T' */
    {"ugod", 0x55, 6, 18, 5, ugod_attacks, NULL,
        MF_LIKES_MAGIC | MF_REGEN | MF_REGEN2 | MF_COLD_HEAVY | MF_FIRE_HEAVY, 37},  /* 'U' */
    {"xerp", 0x58, 7, 6, 7, xerp_attacks, xerp_hook,
        MF_LIKES_MAGIC | MF_HOOK_TURN | MF_REGEN | MF_COLD_HEAVY | MF_FIRE_HEAVY, 100},  /* 'X' */
  },
  {
    {"phase shifter", 0x50, 8, 20, 7, phase_shifter_attacks, phase_shifter_hook,
        MF_HOOK_TURN | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY, 147},  /* 'P' */
    {"hydra", 0x48, 9, 6, 8, hydra_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY, 178},  /* 'H' */
    {"vampire", 0x56, 8, 20, 9, vampire_attacks, vampire_hook,
        MF_HOOK_TURN | MF_HOOK_CREATE | MF_FIRE_HEAVY | MF_UNDEAD, 239},  /* 'V' */
    {"wumpus", 0x57, 8, 3, 8, wumpus_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 125},  /* 'W' */
    {"rock lobster", 0x4c, 8, 20, 12, rock_lobster_attacks, NULL, MF_LIKES_MAGIC | MF_LARGE, 165},  /* 'L' */
    {"zelomp", 0x5a, 9, 8, 7, zelomp_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY, 132},  /* 'Z' */
    {"chameleon", 0x3a, 6, 5, 4, chameleon_attacks, chameleon_hook,
        MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_HEAVY, 61},  /* ':' */
  },
  {
    {"dragon", 0x44, 10, 9, 11, dragon_attacks, dragon_hook,
        MF_HOOK_TURN | MF_HOOK_CREATE | MF_HOOK_GOAL | MF_COLD_LIGHT | MF_COLD_HEAVY | MF_LARGE, 307},  /* 'D' */
    {"energar", 0x45, 10, 20, 7, energar_attacks, energar_hook,
        MF_LIKES_MAGIC | MF_HOOK_TURN | MF_HOOK_BUMP | MF_COLD_LIGHT | MF_COLD_HEAVY | MF_FIRE_LIGHT | MF_FIRE_HEAVY | MF_LARGE, 511},  /* 'E' */
    {"floor fiend", 0x3b, 10, 3, 7, floor_fiend_attacks, floor_fiend_hook,
        MF_HOOK_BUMP | MF_HOOK_CREATE | MF_HOOK_SWALLOW | MF_COLD_LIGHT | MF_FIRE_LIGHT | MF_LARGE, 370},  /* ';' */
    {"landshark", 0x26, 11, 8, 10, landshark_attacks, NULL, MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 230},  /* '&' */
    {"argus", 0x7d, 10, 25, 9, argus_attacks, argus_hook,
        MF_LIKES_MAGIC | MF_HOOK_TURN | MF_HOOK_CREATE | MF_COLD_HEAVY | MF_FIRE_LIGHT | MF_LARGE, 532},  /* '}' */
    {"mega-worm", 0x4d, 15, 9, 4, mega_worm_attacks, worm_hook,
        MF_HOOK_SWALLOW | MF_COLD_HEAVY | MF_FIRE_HEAVY | MF_LARGE, 486},  /* 'M' */
    {"demon", 0x64, 10, 9, 14, demon_attacks, demon_hook,
        MF_HOOK_TURN | MF_HOOK_CREATE | MF_COLD_LIGHT | MF_FIRE_LIGHT | MF_LARGE, 313},  /* 'd' */
  },
};

struct permonst mon_extra[3] = {
    {"vampire bat", 0x62, 8, 40, 9, vampire_bat_attacks, vampire_bat_hook,
        MF_HOOK_TURN | MF_HOOK_SWALLOW | MF_FIRE_HEAVY | MF_UNDEAD, 127},
    {"shopkeep", 0x01, 14, 36, 22, shopkeep_attacks, shopkeeper_hook,
        MF_HOOK_TURN | MF_HOOK_CREATE | MF_HOOK_GOAL | MF_REGEN | MF_REGEN2, 573},
    {"guard", 0x01, 15, 20, 12, guard_attacks, guard_hook,
        MF_HOOK_TURN | MF_HOOK_CREATE | MF_COLD_LIGHT | MF_FIRE_LIGHT, 294},
};
