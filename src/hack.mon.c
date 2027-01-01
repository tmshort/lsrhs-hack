/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.mon.c -- monster turn / movement / creation  (EXE 0x7d0e-0x9049)
 *
 * Reconstructed from HACK.EXE (Jay Fenlason's Hack, DOS port, Lattice C 2.1).
 * Behaviour, messages and RNG call order follow the EXE; the original small-model
 * DS-offset arithmetic is expressed with pos_t indices and typed structs.
 *
 * Conventions used in this file (see analysis/NOTES_m5.md for the evidence):
 *   - "mtmp" (DS:1770) is the current monster; dochug()/steal()/justswld() etc. work on it.
 *   - Instance flag byte mattr (monst+4) and mmode (monst+5): see MATTR_* / MMODE_* below.
 *   - Cell flag byte levl[p].fl: see CF_* below.
 *   - A monster's attack list is an array of struct attack (permonst.attacks); its "special" function is
 *     permonst.hook, which the EXE called through a near pointer with a small selector argument
 *     (0 = periodic, 2 = creation, 3 = swallowed, 5 = where do I want to go?).
 */
#include <stdint.h>
#include "hack.h"
#include "hack.obj.h"
#include "hack.misc.h"
#include "hack.lev.h"
#include "hack.mon.h"
#include "hack.mattk.h"
#include "hack.move.h"
#include "hack.inv.h"
#include "hack.pri.h"

/* ------------------------------------------------------------------------------------
 * Special-function dispatch (replaces the EXE's near-pointer calls)
 * ------------------------------------------------------------------------------------ */
/* Call the monster's special function with selector sel (only monsters whose mflags have a MF_HOOK_* bit have one). */
#ifdef HACK_TESTHOOKS
/* test only: HACK_FXLOG=file appends one line for each special function that runs: kind, monster, function's offset from fxlog
 * (nm on the binary gives the names).  Kinds: H = a monster's hook (with its selector), E = an attack effect. */
static void fxlog(char kind, const struct monst *m, int sel, void (*fn)(void))
{
    static FILE *f;
    static int init;
    if (!init) { const char *n = getenv("HACK_FXLOG"); init = 1; if (n) f = fopen(n, "a"); }
    if (f) { fprintf(f, "%c %s %d %ld\n", kind, m->mdat.mname, sel, (long)((char *)fn - (char *)fxlog));   /* offset from fxlog: same in every run */ fflush(f); }
}
#endif

static int call_special(const struct monst *m, int sel)
{
#ifdef HACK_TESTHOOKS
    if (m->mdat.hook != NULL)
        fxlog('H', m, sel, (void (*)(void))m->mdat.hook);
#endif
    return m->mdat.hook != NULL ? m->mdat.hook(sel) : 0;
}

/* run an attack-effect function (an effect ignores its argument) */
static void call_effect(mattk_fn_t effect)
{
#ifdef HACK_TESTHOOKS
    if (effect != NULL)
        fxlog('E', mtmp, 0, (void (*)(void))effect);
#endif
    if (effect != NULL)
        effect(0);
}

/* ------------------------------------------------------------------------------------
 * Small utilities
 * ------------------------------------------------------------------------------------ */
static int monster_speed(const struct monst *m)   /* word at monst+0xb */
{
    return m->mdat.mspeed;
}

static int is_fought(const struct monst *m)
{
    return m == fight_target;
}

static const struct permonst *mon_flat(int i)
{
    return &mon[i / 7][i % 7];
}

/* ------------------------------------------------------------------------------------
 * EXE f89e5: the monster that has swallowed you chews on you
 * ------------------------------------------------------------------------------------ */
/* EXE f89e5 */
void youswld(const char *msg, int dmg, int limit)
{
    int old;

    if (dmg < 1)
        dmg = 1;
    u_hp -= dmg;
    old = u_swallowed;
    u_swallowed++;
    if (old == limit)
        u_hp = -1;
    redraw_flags |= REDRAW_HP;
    monnam(msg, mtmp);
}

/* EXE f8995: mtmp swallows you; msg is e.g. "%s%s swallows you!" */
void justswld(const char *msg)
{
    struct monst *m = mtmp;
    pos_t oldpos;

    u_swallowed = 1;
    m->mmode &= ~MMODE_MSTAT_MASK;
    oldpos = m->mpos;
    u_trap_turns = 0;
    u_stuck = m;
    show_background(oldpos);
    m->mpos = u_pos;
    swallowed_screen();
    monnam(msg, mtmp);
}

/* ------------------------------------------------------------------------------------
 * Display of a monster
 * ------------------------------------------------------------------------------------ */
/* EXE f8e54: draw monster m at its position (if the player can see it) */
void mon_display(struct monst *m)
{
    pos_t p = m->mpos;

    if (!(m->mattr & MATTR_DETECTED)) {
        if ((levl[p].fl & CF_CANSEE) && (!(m->mattr & MATTR_INVIS) || u_see_invisible))
            set_glyph(p, m->mdat.mlet);
    } else {
        unsigned char fl = levl[p].fl;
        if ((!(fl & CF_SEEN) && !(fl & CF_NEW)) || levl[p].scrsym == ' ')
            m->mattr |= MATTR_UNSEEN_CELL;
        else
            m->mattr &= BITS_NOT(MATTR_UNSEEN_CELL);
        set_glyph(p, m->mdat.mlet);
    }
}

/* ------------------------------------------------------------------------------------
 * Cell / path helpers
 * ------------------------------------------------------------------------------------ */
/* EXE f86c8: can a monster step onto p?  0 = yes, 1 = no, 2 = closed door (passable rarely) */
static int m_cellcheck(pos_t p)
{
    struct room *room;
    int i;

    if (p < 0 || p >= NCELLS)
        return 1;
    if (cell_typ(p) > CT_SDOOR) {
        if (mon_at(p) == NULL && p != u_pos) {
            if (cell_typ(p) != CT_DOOR)
                return 0;
            room = roomat(p);
            if (room == NULL)            /* GUESS: EXE would run off the table */
                return 0;
            for (i = 0; i < ROOM_NDOORS && room->doors[i] != p; i++)
                ;
            if (i >= ROOM_NDOORS || (room->locked & (1 << i)) == 0)
                return 0;
            return 2;
        }
    }
    return 1;
}

/* EXE f8668: list the exits (doors, up to 6) of room r with their distance to `from`.
 * Doors that are type CT_SDOOR are skipped.  Returns the number of candidates. */
static int door_goals(const struct room *r, pos_t from, struct cand *out)
{
    int i, n = 0;

    for (i = 0; i < ROOM_NDOORS && r->doors[i] != 0; i++) {
        if (cell_typ(r->doors[i]) != CT_SDOOR) {
            out[n].dist = dist_manhattan(r->doors[i], from);
            out[n].pos = r->doors[i];
            n++;
        }
    }
    return n;
}

/* EXE f842d: where does mtmp want to go?  (returns a cell) */
pos_t m_goal(void)
{
    pos_t mpos = mtmp->mpos;
    unsigned char mmode = mtmp->mmode;
    struct room *room = roomat(mpos);
    struct cand list[10];
    int n, i, best, k;
    pos_t q;

    if ((mmode & MMODE_MSTAT_MASK) == MSTAT_FLEE) {
        /* run away: head for an exit far from you */
        n = 0;
        if (room != u_room || cell_typ(mpos) == CT_ROOM) {
            /* The maze has no rooms, but u_room may still be set there: the EXE dies with a divide error in rn2(0). */
            if (room == NULL && (nroom > 1 || (nroom == 1 && u_room != &rooms[0]))) {
                do {
                    room = &rooms[rn2(nroom)];
                } while (room == u_room);
            }
            if (room != NULL)
                n = door_goals(room, u_pos, list);
        }
        if (n == 0) {
            for (k = 0; k < NDIR; k++) {
                q = mpos + dirs[k];
                if (m_cellcheck(q) == 0) {
                    list[n].dist = dist_manhattan(q, u_pos);
                    list[n].pos = q;
                    n++;
                }
            }
        }
        if (n == 0)
            return u_pos;
        best = 0;
        for (i = 1; i < n; i++)
            if (list[best].dist < list[i].dist)
                best = i;
        return list[best].pos;
    }

    /* approach */
    if (room == u_room)
        return u_pos;
    n = 0;
    if (room == NULL) {
        if (u_room == NULL)
            return u_pos;
        n = door_goals(u_room, mpos, list);      /* result is overwritten below unless in a room */
    }
    if (cell_typ(mpos) == CT_ROOM) {
        if (room != NULL)                        /* GUESS: a room-floor cell always has a room */
            n = door_goals(room, u_pos, list);
    } else {
        /* Outside a room the EXE (f842d, 0x85a5-0x8615) walks the 8 neighbours but never advances its
         * list pointer, then stores the 0 terminator over the first entry.  The list is therefore
         * always empty and the goal is simply your position.  Kept as is: it is how the original plays. */
        n = 0;
    }
    if (n == 0)
        return u_pos;
    best = 0;
    for (i = 1; i < n; i++)
        if (list[i].dist < list[best].dist)
            best = i;
    return list[best].pos;
}

/* EXE f8939: goal = the first gold pile lying in the same room as mtmp (else you) */
pos_t gold_goal(void)
{
    struct room *room = roomat(mtmp->mpos);
    struct gold *g;

    if (room == NULL)
        return m_goal();
    for (g = fgold; g; g = g->ngold)
        if (roomat(g->gpos) == room)
            return g->gpos;
    return u_pos;
}

/* ------------------------------------------------------------------------------------
 * Monster movement (one step)
 * ------------------------------------------------------------------------------------ */
/* EXE f81c6: move mtmp one step.  Returns 1 if the monster acted (moved or tried to). */
static int m_move(void)
{
    struct monst *m = mtmp;
    pos_t omp, nmp, goal;
    struct cand list[9];
    int n, i, best, k, r;

    if (m == u_stuck)
        return 0;
    omp = m->mpos;

    if ((m->mattr & MATTR_SPEED_MASK) == 1 || (u_invisible != 0 && m->data != &mon_extra[1])) {
        /* random walk */
        int d9 = dirs[rn2(9)];
        if (m_cellcheck(omp + d9) != 0)
            return 1;
        nmp = omp + d9;
    } else {
        if (!(m->mdat.mflags & MF_HOOK_GOAL))
            goal = m_goal();
        else
            goal = call_special(m, 5);
        if (m->mpos == goal)
            return 0;
        n = 0;
        for (k = 0; k < 9; k++) {                 /* includes the "stay" entry dirs[8] */
            pos_t delta = dirs[k];
            r = m_cellcheck(omp + delta);
            if (r == 0 || (r == 2 && rn2(0x18 - m->mdat.mhd) == 0)) {
                list[n].pos = delta;
                list[n].dist = dist_manhattan(omp + delta, goal);
                n++;
            }
        }
        if (n == 1) {
            nmp = omp + list[0].pos;
        } else {
            if (n == 0)
                return 0;
            best = 0;
            for (i = 1; i < n; i++)
                if (list[i].dist < list[best].dist)
                    best = i;
            nmp = omp + list[best].pos;
        }
    }

    m = mtmp;
    m->mpos = nmp;
    if (!(m->mattr & MATTR_DETECTED)) {
        if (levl[omp].scrsym == m->mdat.mlet)
            show_background(omp);
        mon_display(mtmp);
    } else {
        if (!(m->mattr & MATTR_UNSEEN_CELL) || (levl[omp].fl & CF_CANSEE)) {
            show_background(omp);
        } else {
            set_glyph(omp, ' ');
            mtmp->mattr &= BITS_NOT(MATTR_UNSEEN_CELL);
        }
        {
            unsigned char fl = levl[nmp].fl;
            if (!(fl & CF_SEEN) && !(fl & CF_NEW))
                mtmp->mattr |= MATTR_UNSEEN_CELL;
            if (levl[nmp].scrsym == ' ')
                mtmp->mattr |= MATTR_UNSEEN_CELL;
            set_glyph(nmp, mtmp->mdat.mlet);
        }
    }
    return 1;
}

/* ------------------------------------------------------------------------------------
 * Hit message
 * ------------------------------------------------------------------------------------ */
/* EXE f8133: announce that mtmp hit you hit_count times */
static void mhit(void)
{
    static const char *const numword[] = { "three", "four", "five", "six", "seven", "eight" };
    char numbuf[16];
    const char *times;

    if (run_mode >= RUN_FIGHT && is_fought(mtmp))
        return;
    /* The EXE's table (DS:1796) has words for 3 to 8 hits only; more hits read the bytes after the table as a string pointer and
     * print garbage.  GUESS: print the number instead (a deep level, a monster with many attacks). */
    if (hit_count >= 3 && hit_count - 3 < (int)(sizeof numword / sizeof numword[0])) {
        times = numword[hit_count - 3];
    } else {
        snprintf(numbuf, sizeof numbuf, "%d", hit_count);
        times = numbuf;
    }
    if (hit_count == 2)
        monnam("%s%s hits twice!", mtmp);
    else if (hit_count == 1)
        monnam("%s%s hits!", mtmp);
    else if (!(levl[mtmp->mpos].fl & CF_CANSEE))
        pline("It hits %s times!", times);
    else
        pline("The %s hits %s times!", mtmp->mdat.mname, times);
}

/* ------------------------------------------------------------------------------------
 * One monster's turn
 * ------------------------------------------------------------------------------------ */
/* EXE f7d0e: mtmp takes its turn */
void dochug(void)
{
    int dir, tmp, speed;
    mattk_fn_t pending = NULL;            /* pending attack-effect function, NULL = none */
    const struct attack *ap;
    unsigned more;

    /* shape changers */
    if ((mtmp->mattr & MATTR_CHAM) && rn2(6) == 0) {
        int lev = rn1(6, 2);
        int idx = rn2(7);
        newcham(mtmp, &mon[lev][idx]);
    }

    /* regeneration */
    if (mtmp->mhp < mtmp->orig_hp) {
        unsigned div = 0x12u - (unsigned)mtmp->mdat.mhd;     /* 0 for a guard toughened to 18: a divide error in the EXE */
        if ((mtmp->mdat.mflags & MF_REGEN) || (div != 0 && moves % div == 0))
            mtmp->mhp++;
        if (mtmp->mdat.mflags & MF_REGEN2) {
            if (mtmp->mhp < mtmp->orig_hp)
                mtmp->mhp++;
            if (mtmp->mhp < mtmp->orig_hp)
                mtmp->mhp++;
        }
    }

    if ((mtmp->mmode & MMODE_MSTAT_MASK) == MSTAT_FROZ || (mtmp->mattr & MATTR_SINV))
        return;

    if ((mtmp->mmode & MMODE_MSTAT_MASK) == MSTAT_SLEEP) {
        if (u_stealth != 0 || !(levl[mtmp->mpos].fl & CF_CANSEE))
            return;
        if (u_aggravate == 0 && rn2(7) != 0)
            return;
        mtmp->mmode &= ~MMODE_MSTAT_MASK;
    }

    /* the monster holding / swallowing you */
    if (mtmp == u_stuck) {
        if (!(mtmp->mdat.mflags & MF_HOOK_SWALLOW)) {
            if (u_swallowed != 0)
                youswld("%s%s digests you!", d(2, 4), 12);
        } else {
            call_special(mtmp, 3);
        }
        if (u_hp < 1)
            killer = mtmp->mdat.mname;
    }

    if (!(mtmp->mattr & MATTR_CANCELLED) && (mtmp->mdat.mflags & MF_HOOK_TURN))
        call_special(mtmp, 0);

    dir = mon_line_to_you(1);                    /* nonzero if you are adjacent */

    speed = monster_speed(mtmp);
    tmp = rn2(20);
    if (tmp < speed) {
        int skip = 0;
        if (dir != 0 && (mtmp->mattr & MATTR_SPEED_MASK) != 1 &&
            (mtmp->mmode & MMODE_MSTAT_MASK) != MSTAT_FLEE) {
            if (rn2((mtmp->mattr & MATTR_INVIS) ? 2 : 15) != 0)
                skip = 1;
        }
        if (!skip && m_move()) {
            if (monster_speed(mtmp) < 0x15)
                return;
            dir = mon_line_to_you(1);
        }
    }

    /* attack */
    ap = mtmp->mdat.attacks;
    if (((mtmp->mmode & MMODE_PEACE_MASK) >> MMODE_PEACE_SHIFT) == 0 && dir != 0 &&
        ap->sides != 0 &&
        (u_invisible == 0 || rn2(8) == 0) && u_swallowed == 0) {
        int fought = is_fought(mtmp);

        hit_flag = 0;
        hit_count = 0;
        if (u_berserk == 0 && (run_mode < RUN_FIGHT || !fought))
            nomul(0);

        do {
            int dmg;

            more = ap->flags & AT_MORE;
            dmg = d(ap->dice, ap->sides);
            if (mhitu_roll(mtmp->mdat.mhd, dmg, 1) != 0) {
                if (ap->flags & AT_SETHIT)
                    hit_flag |= 1;
                if (ap->flags & AT_CLRHIT)
                    hit_flag &= 1;
                if ((ap->flags & AT_EFFECT_HIT) && !(mtmp->mattr & MATTR_CANCELLED)) {
                    if (pending)
                        call_effect(pending);
                    pending = ap->effect;
                }
            }
            if ((ap->flags & AT_EFFECT_IFHIT) && hit_flag != 0 && !(mtmp->mattr & MATTR_CANCELLED)) {
                if (pending)
                    call_effect(pending);
                pending = ap->effect;
            }
            if ((ap->flags & AT_MORE_IF_HIT) && hit_flag != 0)
                more++;
            ap++;
        } while (more != 0);

        if (hit_count == 0) {
            if (run_mode < RUN_FIGHT || !is_fought(mtmp))
                monnam("%s%s misses", mtmp);
        } else {
            mhit();
            if (pending)
                call_effect(pending);
            if (u_hp < 1)
                killer = mtmp->mdat.mname;
        }
        if (run_mode == RUN_FIGHT && u_hp < (u_hpmax >> 2)) {
            pline("You are losing!");
            nomul(0);
        }
    }

    /* extra moves for very fast monsters */
    tmp = monster_speed(mtmp);
    for (;;) {
        tmp -= 20;
        if (tmp <= rnd(20))
            break;
        m_move();
    }
}

/* ------------------------------------------------------------------------------------
 * Ranged attack from a distance
 * ------------------------------------------------------------------------------------ */
/* EXE f88de: if you are in line within 8 squares and mtmp has a clear shot, fire a ray of type
 * raytype (0 magic missile, 1 fire, 2 sleep, 3 cold, 4 death, 5 lightning) at you */
void m_throw(int raytype)
{
    int dir;
    pos_t endp;

    if (u_swallowed != 0)
        return;
    dir = mon_line_to_you(8);
    if (dir != 0) {
        struct monst *first = bhit(-dir, 8, &endp);
        if (first == mtmp) {
            nomul(0);
            buzz(raytype, mtmp->mpos, dir, 0x14);
        }
    }
}

/* ------------------------------------------------------------------------------------
 * Stealing
 * ------------------------------------------------------------------------------------ */
/* EXE f8777: mtmp steals a random inventory item (never one of the last two, as in the EXE) */
void steal(void)
{
    struct obj *o, *p;
    int n, r, idx;

    n = 0;
    for (o = invent; o; o = o->nobj)
        n++;
    if (n == 0)                      /* GUESS: callers guarantee a non-empty inventory (EXE would trap on rn2(0)) */
        return;
    r = rn2(n);
    o = invent;
    for (idx = r - 1; idx > 1; idx--)  /* quirk: r<=2 selects the first item, else item r-2 */
        o = o->nobj;

    u_wtcur -= obj_weight(o);
    if (o == uarms) {
        u_ac -= obj_spe(o) + 2;
        uarms = NULL;
        redraw_flags |= REDRAW_AC;
    } else if (o == uarm) {
        u_ac -= uarm->otyp + obj_spe(o);
        uarm = NULL;
        redraw_flags |= REDRAW_AC;
    } else if (o == uleft) {
        uleft = NULL;
        ringoff_effects(o);
    } else if (o == uright) {
        uright = NULL;
        ringoff_effects(o);
    }
    if (o == uwep)
        uwep = NULL;
    if (o->ofl & OF_LIT)
        unlight(o);

    /* unlink from invent (EXE f560) */
    if (invent == o) {
        invent = o->nobj;
    } else {
        for (p = invent; p && p->nobj != o; p = p->nobj)
            ;
        if (p)
            p->nobj = o->nobj;
    }
    o->nobj = (mtmp)->minvent;
    (mtmp)->minvent = o;

    if (!(levl[mtmp->mpos].fl & CF_CANSEE))
        strcpy(linebuf, "It stole ");
    else
        snprintf(linebuf, sizeof linebuf, "The %s stole ", mtmp->mdat.mname);
    objnam(o, linebuf + strlen(linebuf));      /* m8 EXE fbe27: appends the description */
    pline("%s", linebuf);
}

/* ------------------------------------------------------------------------------------
 * Teleporting and placing monsters
 * ------------------------------------------------------------------------------------ */
/* EXE f8a26: move monster m to a random legal cell */
void rloc(struct monst *m)
{
    pos_t p, old;
    int x, y;

    if (m == u_stuck) {
        u_stuck = NULL;
        if (u_swallowed != 0) {
            m->mpos = 0;
            u_swallowed = 0;
            doredraw(NULL);
        }
    }
    old = m->mpos;
    if (old != 0 && levl[old].scrsym == m->mdat.mlet)
        show_background(old);
    do {
        do {
            x = rn2(80);
            y = rn2(23);
            p = XY2POS(x, y);
        } while (m_cellcheck(p) != 0);
    } while (m->mpos == 0 && (levl[p].fl & CF_CANSEE));
    m->mpos = p;
    mon_display(m);
}

/* EXE f8aca: put monster m on a random free cell next to you (widening ring if full) */
void mnexto(struct monst *m)
{
    static pos_t cand[NCELLS];
    int n = 0;
    pos_t a = u_pos, b = u_pos, c = u_pos, dd = u_pos;   /* uVar2, uVar1, local_38, local_3a */
    pos_t hi_a, lo_b, q;

    do {
        hi_a = a + DIR_NE;
        c = c + DIR_SE;
        dd = dd + DIR_SW;
        lo_b = b + DIR_NW;
        for (q = lo_b; q <= hi_a; q += DIR_E)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        for (q = dd; q <= c; q += DIR_E)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        for (q = b + DIR_W; q < dd; q++)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        for (q = a + DIR_E; q < c; q++)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        b = lo_b;
        a = hi_a;
    } while (n == 0);
    m->mpos = cand[rn2(n)];
    mon_display(m);
}

/* ------------------------------------------------------------------------------------
 * Shape changing and creation
 * ------------------------------------------------------------------------------------ */
/* EXE f8bfc: change monster m into template t (steps back over genocided templates) */
void newcham(struct monst *m, const struct permonst *t)
{
    pos_t p;
    uintptr_t base = (uintptr_t)&mon[0][0];
    int hp;

    mtmp = m;
    p = m->mpos;
    if (p != 0 && levl[p].scrsym == m->mdat.mlet)
        show_background(p);
    m->mattr &= BITS_NOT(MATTR_SINV | MATTR_INVIS);                        /* clears sinv and invis */
    while (t->mlet == 0 && (uintptr_t)t > base)
        t--;
    if ((uintptr_t)t == base) {            /* nothing left: retry from the last template */
        newcham(m, mon_flat(MON_NTEMPL - 1));
        return;
    }
    memcpy(&m->mdat, t, sizeof(struct permonst));
    m->data = t;
    hp = (t->mhd == 0) ? rnd(4) : d(t->mhd, 8);
    m->orig_hp = hp;
    m->mhp = hp;
    if (m->mdat.mflags & MF_HOOK_CREATE)
        call_special(m, 0);
    if (m->mpos != 0)
        mon_display(m);
}

/* EXE f8cdb: create a monster.  pm == NULL picks a random one appropriate to dlevel.
 * The new monster is linked at the head of fmon with mpos == 0; the caller places it.
 * Returns NULL if the template has been genocided. */
struct monst *makemon(const struct permonst *pm)
{
    struct monst *m, *saved;
    int lev, hp;

    if (pm == NULL) {
        if (maze_level == 0 && rn2(3) != 0) {
            pm = &mon_extra[2];
        } else {
            int dl3 = dlevel / 3;
            do {
                if (rn2(3) == 0) {
                    lev = rn2(dl3 + 1);
                    if (lev > 7)
                        lev = rn1(4, 4);
                } else if (dl3 < 8) {
                    lev = dl3;
                } else {
                    lev = 7;
                }
                pm = &mon[lev][rn2(7)];
            } while (pm->mlet == 0);
        }
    } else if (pm->mlet == 0) {
        if (u_pos != 0 && u_blind == 0)
            pline("The %s vanishes!", pm->mname);
        return NULL;
    }

    m = alloc(sizeof(struct monst));
    memset(m, 0, sizeof *m);
    m->mpos = 0;
    m->minvent = NULL;
    m->mgold = 0;
    m->mmode = 0;
    m->mattr = 0;
    m->data = pm;
    memcpy(&m->mdat, pm, sizeof(struct permonst));
    m->nmon = fmon;
    fmon = m;
    hp = (pm->mhd == 0) ? rnd(4) : d(pm->mhd, 8);
    m->orig_hp = hp;
    m->mhp = hp;
    if (m->mdat.mflags & MF_HOOK_CREATE) {
        saved = mtmp;
        mtmp = m;
        call_special(m, 2);
        mtmp = saved;
    }
    return m;
}

/* ------------------------------------------------------------------------------------
 * Removal of a monster
 * ------------------------------------------------------------------------------------ */
static struct monst *graveyard[GRAVE_MAX];
static int ngrave;

/* free the monster records kept alive by delmon() (called at the start of every monster pass) */
void free_dead_monsters(void)
{
    while (ngrave > 0)
        free(graveyard[--ngrave]);
}

/* EXE f8ef6: unlink and free monster m, dropping its gold and loot on its cell */
void delmon(struct monst *m)
{
    pos_t p = m->mpos;
    struct obj *loot = (m)->minvent;
    unsigned char mattr = m->mattr;
    unsigned char mlet = m->mdat.mlet;
    struct monst **pp;

    if (m->mgold != 0) {
        struct gold *g;
        for (g = fgold; g; g = g->ngold)
            if (g->gpos == p)
                break;
        if (g == NULL) {
            g = alloc(sizeof(struct gold));
            memset(g, 0, sizeof *g);
            g->ngold = fgold;
            g->gpos = p;
            g->amount = (unsigned)m->mgold;            /* gold amount lives in the word at +4 */
            fgold = g;
        } else {
            g->amount += (unsigned)m->mgold;
        }
        if (!(levl[p].fl & CF_CANSEE))
            levl[p].fl |= CF_OBJ;
        else
            set_glyph(p, '$');
    }

    if (loot != NULL) {
        struct obj *o, *next;
        char first_olet = loot->olet;
        struct obj *objs = fobj;   /* DS:4608 = floor object list */
        for (o = loot; o; o = next) {
            next = o->nobj;
            addobj(o, &objs, p);
        }
        fobj = objs;
        /* The EXE re-reads the first object's position here; addobj sets it to p. */
        if (u_pos == p || !(levl[p].fl & CF_CANSEE))
            levl[p].fl |= CF_OBJ;
        else
            set_glyph(p, first_olet);
        (m)->minvent = NULL;
    }

    for (pp = &fmon; *pp && *pp != m; pp = &(*pp)->nmon)
        ;
    if (*pp)
        *pp = m->nmon;
    /* The EXE frees the record but leaves `mtmp` (DS:1770) pointing at it, and the memory is still intact when
     * the rest of that monster's turn runs (e.g. a xerp whose own bouncing missile killed it still gets to
     * attack: "The xerp misses").  Keep the record valid until the next monster pass, then free it. */
    if (ngrave == GRAVE_MAX) {
        free(graveyard[0]);
        memmove(graveyard, graveyard + 1, (GRAVE_MAX - 1) * sizeof graveyard[0]);
        ngrave--;
    }
    graveyard[ngrave++] = m;

    if (!(mattr & MATTR_UNSEEN_CELL)) {
        if (levl[p].scrsym == mlet || (mattr & MATTR_CHAM))
            show_background(p);
    } else {
        set_glyph(p, ' ');
    }

    /* killed() has done these already; a monster removed any other way (destroy monsters, genocide, an explosion) must not leave
     * pointers to it behind, as it does in the EXE. */
    if (m == shopkeeper)
        shopkeeper_gone();
    if (m == u_stuck) {
        u_stuck = NULL;
        if (u_swallowed != 0) {
            u_swallowed = 0;
            doredraw(NULL);
        }
    }
}
