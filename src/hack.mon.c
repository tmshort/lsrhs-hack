/* hack.mon.c -- monster turn / movement / creation  (module m5, EXE 0x7d0e-0x9049)
 *
 * Reconstructed from HACK.EXE (Jay Fenlason's Hack, DOS port, Lattice C 2.1).
 * Behaviour, messages and RNG call order follow the EXE; the original small-model
 * DS-offset arithmetic is expressed with pos_t indices and typed structs.
 *
 * Conventions used in this file (see analysis/NOTES_m5.md for the evidence):
 *   - "mtmp" (DS:1770) is the current monster; dochug()/steal()/justswld() etc. work on it.
 *   - Instance flag byte mb4 (monst+4) and mb5 (monst+5): see MB4_* / MB5_* below.
 *   - Cell flag byte levl[p].fl: see CF_* below.
 *   - A monster's attack list is a run of words in attk_tab, found through
 *     permonst.attk (a DS address; table base DS:1fa4).  The word *before* the
 *     list is the code offset of the monster's "special" function, which the EXE
 *     calls through a near pointer with a small selector argument
 *     (0 = periodic, 2 = creation, 3 = swallowed, 5 = where do I want to go?).
 *     Here code offsets are mapped to functions by attk_fn_table[].
 */
#include <stdint.h>
#include "hack.h"
#include "port.h"

/* ------------------------------------------------------------------------------------
 * Bit names
 * ------------------------------------------------------------------------------------ */

/* monst.mb4 */
#define MB4_MODE_MASK  0x03   /* 1 => wanders randomly in m_move (GUESS: slowed/erratic) */
#define MB4_SINV       0x04   /* hidden / inert: dochug returns immediately */
#define MB4_INVIS      0x08   /* invisible (visible only if gv_48b4, see-invisible, is set) */
#define MB4_CHAM       0x10   /* shape changer: newcham() 1 turn in 6 */
#define MB4_CANCELLED  0x20   /* no special abilities */
#define MB4_SHOWN      0x40   /* GUESS: drawn regardless of sight (detected/remembered monster) */
#define MB4_ONMEM      0x80   /* GUESS: glyph currently shown sits on a remembered/unseen cell */
/* monst.mb5 */
#define MB5_MSTAT_MASK 0x03   /* 0 normal, 1 fleeing, 2 asleep, 3 frozen */
#define MSTAT_FLEE     1
#define MSTAT_SLEEP    2
#define MSTAT_FROZ     3
#define MB5_PEACE_MASK 0x0c   /* GUESS: nonzero => monster does not attack */

/* permonst.mflags (copied to monst.mdat.mflags) */
#define MF_ATTKFN_INIT  0x0010   /* call special fn(2) at creation, fn(0) after newcham */
#define MF_SWALLOWER    0x0020   /* special fn(3) is called while it holds you (instead of digest) */
#define MF_ATTKFN_TURN  0x0004   /* call special fn(0) every turn (if not cancelled) */
#define MF_ATTKFN_GOAL  0x0080   /* special fn(5) returns the monster's movement goal */
#define MF_REGEN        0x0100   /* regenerates 1 hp every turn */
#define MF_REGEN2       0x0200   /* regenerates 2 more hp every turn */

/* attack-list word (attk_tab) */
#define AT_SIDES(w)     ((w) & 0x0f)
#define AT_DICE(w)      (((w) >> 4) & 7)
#define AT_MORE         0x0080   /* another attack word follows */
#define AT_EFFECT_HIT   0x0100   /* word is followed by an effect-function word; run it if this attack hits */
#define AT_SETHIT       0x0200   /* a hit sets gv_1774 |= 1 */
#define AT_CLRHIT       0x0400   /* gv_1774 &= 1 */
#define AT_MORE_IF_HIT  0x0800   /* continue with next attack only if gv_1774 */
#define AT_EFFECT_IFHIT 0x1000   /* followed by an effect word; run it if gv_1774 */

/* levl[p].fl */
#define CF_TYPE(p)      (levl[p].fl & 7)
#define CT_SDOOR        3        /* GUESS: secret door (not offered as exit by door_goals) */
#define CT_DOOR         4
#define CT_ROOM         7        /* room floor */
#define CF_MEMOBJ       0x80     /* "something remembered here" (stolen/dropped loot on unseen cell) */
#define CF_8            0x08
#define CF_SEEN         0x20     /* cell currently in view (monster visible there) */
#define CF_40           0x40

#define ATTK_BASE       0x1fa4   /* DS address of attk_tab[0] */
#define MON_NTEMPL      (8 * 7)

/* The two global lists whose names in hack.h are swapped: DS:4604 holds the *gold* piles
 * (nodes next,pos,amount), DS:4608 holds the floor *objects* (see NOTES_m5.md). */
/* (the swapped declarations have different pointer types, hence the casts) */
#define gold_list       (fgold)
#define set_gold_list(g) (fgold = (g))

/* Readable aliases for anonymous globals (meaning inferred from use in monster code) */
#define u_swallow     gv_489c   /* >0 while swallowed; also the digestion counter */
#define u_invisible   gv_48a2
#define u_blind       gv_48a4
#define u_seeinvis    gv_48b4
#define u_stealth     gv_48b6
#define u_aggravate   gv_48a8
#define u_confuse_etc gv_48ae
#define run_mode      gv_4850   /* >=4: fighting mode ('F'/'k') */
#define hit_count     gv_1772   /* number of hits landed by the current monster this turn */
#define hit_flag      gv_1774   /* "previous attack of the list hit" accumulator */
#define special_level gv_484c

/* ------------------------------------------------------------------------------------
 * Special-function dispatch (replaces the EXE's near-pointer calls)
 * ------------------------------------------------------------------------------------ */
struct attk_fn_ent { unsigned short code; anyfn_t fn; };

#define F(name) ((anyfn_t)(name))
static const struct attk_fn_ent attk_fn_table[] = {
    {0xb839, F(room_explode)}, {0xb93c, F(room_boulder)}, {0xba2e, F(room_summon)}, {0xb492, F(room_slide_walls)},
    {0x9049, F(pickpocket_init)}, {0x9069, F(steal_gold_effect)}, {0x9112, F(acid_blob_hook)}, {0x9200, F(evil_eye_hook)},
    {0x92bf, F(purr_paralyze_effect)}, {0x9305, F(orc_archer_hook)}, {0x933d, F(yellow_light_effect)}, {0x938f, F(weaken_effect)},
    {0xa478, F(give_object_hook)}, {0x93da, F(steal_object_effect)}, {0x9421, F(stalactoid_hook)}, {0x94fc, F(shock_effect)},
    {0x953d, F(blob_split_hook)}, {0x959c, F(digest_effect)}, {0x95b2, F(swallow_effect)}, {0x95c0, F(centaur_hook)},
    {0x95cd, F(cockatrice_self_stone)}, {0x9600, F(cockatrice_touch_effect)}, {0x96c1, F(ghost_hook)}, {0x979f, F(touch_paralyze_effect)},
    {0x97ec, F(bee_sting_effect)}, {0x980d, F(viper_bite_effect)}, {0x982e, F(ice_ball_explode_effect)}, {0x98b9, F(crush_effect)},
    {0x98e4, F(grab_effect)}, {0x9925, F(rust_effect)}, {0x9947, F(teleporter_hook)}, {0x99a9, F(level_change_effect)},
    {0xa1b0, F(entangle_effect)}, {0x99c4, F(mimic_hook)}, {0x9a46, F(xerp_hook)}, {0x9a66, F(phase_shifter_hook)},
    {0x9b16, F(vampire_hook)}, {0x9b6f, F(drain_level_effect)}, {0x9b8f, F(chameleon_hook)}, {0x9bdd, F(dragon_hook)},
    {0x9c2d, F(energar_hook)}, {0x9cb5, F(shock_paralyze_effect)}, {0x9cef, F(floor_fiend_hook)}, {0x9d49, F(engulf_effect)},
    {0x9d51, F(argus_hook)}, {0x9e42, F(worm_hook)}, {0x9e84, F(swallow_effect2)}, {0x9e92, F(demon_hook)},
    {0x9ec3, F(vampire_bat_hook)}, {0x9f46, F(bite_hold_effect)}, {0x9f8d, F(shopkeeper_hook)}, {0xa15b, F(guard_hook)},
};
#undef F

static anyfn_t attk_fn_lookup(unsigned code)
{
    size_t i;
    for (i = 0; i < sizeof attk_fn_table / sizeof attk_fn_table[0]; i++)
        if (attk_fn_table[i].code == code)
            return attk_fn_table[i].fn;
    return NULL;
}

/* index of the first attack word of a template inside attk_tab */
static int attk_index(const struct permonst *pm)
{
    return ((int)pm->attk - ATTK_BASE) / 2;
}

/* call the monster's special function (word preceding its attack list) with selector sel */
static int call_special(const struct monst *m, int sel)
{
    anyfn_t fn = attk_fn_lookup(attk_tab[attk_index(&m->mdat) - 1]);
    return fn ? ((int (*)(int))fn)(sel) : 0;
}

/* call an effect function given by its code offset, no argument */
static void call_effect(unsigned code)
{
    anyfn_t fn = attk_fn_lookup(code);
    if (fn)
        ((int (*)(void))fn)();
}

/* ------------------------------------------------------------------------------------
 * Small utilities
 * ------------------------------------------------------------------------------------ */
static int monster_speed(const struct monst *m)   /* word at monst+0xb */
{
    return m->mdat.m5 | (m->mdat.m6 << 8);
}

static int manhattan(pos_t a, pos_t b)            /* EXE f7c55 (inlined) */
{
    int dx = POS_X(a) - POS_X(b), dy = POS_Y(a) - POS_Y(b);
    return abs(dx) + abs(dy);
}

static struct monst *monst_at(pos_t p)            /* EXE f546 on fmon */
{
    struct monst *m;
    for (m = fmon; m; m = m->nmon)
        if (m->mpos == p)
            return m;
    return NULL;
}

static int obj_spe(const struct obj *o)          /* signed 6-bit enchantment (arith. shift in the EXE) */
{
    return (short)o->ofl >> 10;
}


static int is_fought(const struct monst *m)
{
    return m == gv_1c56;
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
    old = u_swallow;
    u_swallow++;
    if (old == limit)
        u_hp = -1;
    redraw_flags |= 4;
    monnam(msg, mtmp);
}

/* EXE f8995: mtmp swallows you; msg is e.g. "%s%s swallows you!" */
void justswld(const char *msg)
{
    struct monst *m = mtmp;
    pos_t oldpos;

    u_swallow = 1;
    m->mb5 &= ~MB5_MSTAT_MASK;
    oldpos = m->mpos;
    gv_4898 = 0;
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

    if (!(m->mb4 & MB4_SHOWN)) {
        if ((levl[p].fl & CF_SEEN) && (!(m->mb4 & MB4_INVIS) || u_seeinvis))
            set_glyph(p, m->mdat.mlet);
    } else {
        unsigned char fl = levl[p].fl;
        if ((!(fl & CF_8) && !(fl & CF_40)) || levl[p].scrsym == ' ')
            m->mb4 |= MB4_ONMEM;
        else
            m->mb4 &= 0x7f;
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
    if (CF_TYPE(p) > 3) {
        if (monst_at(p) == NULL && p != u_pos) {
            if (CF_TYPE(p) != CT_DOOR)
                return 0;
            room = roomat(p);
            if (room == NULL)            /* GUESS: EXE would run off the table */
                return 0;
            for (i = 0; i < 6 && room->w[i] != p; i++)
                ;
            if (i >= 6 || (room->w[6] & (1 << i)) == 0)
                return 0;
            return 2;
        }
    }
    return 1;
}

/* candidate step: target cell and its distance score */
struct cand { pos_t pos; int dist; };

/* EXE f8668: list the exits (doors, up to 6) of room r with their distance to `from`.
 * Doors that are type CT_SDOOR are skipped.  Returns the number of candidates. */
static int door_goals(const struct room *r, pos_t from, struct cand *out)
{
    int i, n = 0;

    for (i = 0; i < 6 && r->w[i] != 0; i++) {
        if (CF_TYPE(r->w[i]) != CT_SDOOR) {
            out[n].dist = manhattan(r->w[i], from);
            out[n].pos = r->w[i];
            n++;
        }
    }
    return n;
}

/* EXE f842d: where does mtmp want to go?  (returns a cell) */
pos_t m_goal(void)
{
    pos_t mpos = mtmp->mpos;
    unsigned char mb5 = mtmp->mb5;
    struct room *room = roomat(mpos);
    struct cand list[10];
    int n, i, best, k;
    pos_t q;

    if ((mb5 & MB5_MSTAT_MASK) == MSTAT_FLEE) {
        /* run away: head for an exit far from you */
        n = 0;
        if (room != u_room || CF_TYPE(mpos) == CT_ROOM) {
            if (room == NULL) {
                do {
                    room = &rooms[rn2(nroom)];
                } while (room == u_room);
            }
            n = door_goals(room, u_pos, list);
        }
        if (n == 0) {
            for (k = 0; k < NDIR; k++) {
                q = mpos + dirs[k];
                if (m_cellcheck(q) == 0) {
                    list[n].dist = manhattan(q, u_pos);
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
    if (CF_TYPE(mpos) == CT_ROOM) {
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
    struct gen *g;

    if (room == NULL)
        return m_goal();
    for (g = gold_list; g; g = g->ngen)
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

    if ((m->mb4 & MB4_MODE_MASK) == 1 || (u_invisible != 0 && m->data != &mon_extra[1])) {
        /* random walk */
        int d9 = dirs[rn2(9)];
        if (m_cellcheck(omp + d9) != 0)
            return 1;
        nmp = omp + d9;
    } else {
        if (!(m->mdat.mflags & MF_ATTKFN_GOAL))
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
                list[n].dist = manhattan(omp + delta, goal);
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
    if (!(m->mb4 & MB4_SHOWN)) {
        if (levl[omp].scrsym == m->mdat.mlet)
            show_background(omp);
        mon_display(mtmp);
    } else {
        if (!(m->mb4 & MB4_ONMEM) || (levl[omp].fl & CF_SEEN)) {
            show_background(omp);
        } else {
            set_glyph(omp, ' ');
            mtmp->mb4 &= 0x7f;
        }
        {
            unsigned char fl = levl[nmp].fl;
            if (!(fl & CF_8) && !(fl & CF_40))
                mtmp->mb4 |= MB4_ONMEM;
            if (levl[nmp].scrsym == ' ')
                mtmp->mb4 |= MB4_ONMEM;
            set_glyph(nmp, mtmp->mdat.mlet);
        }
    }
    return 1;
}

/* ------------------------------------------------------------------------------------
 * Hit message
 * ------------------------------------------------------------------------------------ */
/* EXE f8133: announce that mtmp hit you hit_count times */
void mhit(void)
{
    static const char *const numword[] = { "three", "four", "five", "six", "seven", "eight" };

    if (run_mode > 3 && is_fought(mtmp))
        return;
    if (hit_count == 2)
        monnam("%s%s hits twice!", mtmp);
    else if (hit_count == 1)
        monnam("%s%s hits!", mtmp);
    else if (!(levl[mtmp->mpos].fl & CF_SEEN))
        pline("It hits %s times!", numword[hit_count - 3]);
    else
        pline("The %s hits %s times!", mtmp->mdat.mname, numword[hit_count - 3]);
}

/* ------------------------------------------------------------------------------------
 * One monster's turn
 * ------------------------------------------------------------------------------------ */
/* EXE f7d0e: mtmp takes its turn */
void dochug(void)
{
    int dir, tmp, speed;
    unsigned pending = 0;                 /* pending effect function (code offset), 0 = none */
    const unsigned short *ap;
    unsigned more;

    /* shape changers */
    if ((mtmp->mb4 & MB4_CHAM) && rn2(6) == 0) {
        int lev = rn1(6, 2);
        int idx = rn2(7);
        newcham(mtmp, &mon[lev][idx]);
    }

    /* regeneration */
    if (mtmp->mhp < mtmp->orig_hp) {
        if ((mtmp->mdat.mflags & MF_REGEN) ||
            moves % (0x12u - (unsigned)mtmp->mdat.mhd) == 0)
            mtmp->mhp++;
        if (mtmp->mdat.mflags & MF_REGEN2) {
            if (mtmp->mhp < mtmp->orig_hp)
                mtmp->mhp++;
            if (mtmp->mhp < mtmp->orig_hp)
                mtmp->mhp++;
        }
    }

    if ((mtmp->mb5 & MB5_MSTAT_MASK) == MSTAT_FROZ || (mtmp->mb4 & MB4_SINV))
        return;

    if ((mtmp->mb5 & MB5_MSTAT_MASK) == MSTAT_SLEEP) {
        if (u_stealth != 0 || !(levl[mtmp->mpos].fl & CF_SEEN))
            return;
        if (u_aggravate == 0 && rn2(7) != 0)
            return;
        mtmp->mb5 &= ~MB5_MSTAT_MASK;
    }

    /* the monster holding / swallowing you */
    if (mtmp == u_stuck) {
        if (!(mtmp->mdat.mflags & MF_SWALLOWER)) {
            if (u_swallow != 0)
                youswld("%s%s digests you!", d(2, 4), 12);
        } else {
            call_special(mtmp, 3);
        }
        if (u_hp < 1)
            killer = mtmp->mdat.mname;
    }

    if (!(mtmp->mb4 & MB4_CANCELLED) && (mtmp->mdat.mflags & MF_ATTKFN_TURN))
        call_special(mtmp, 0);

    dir = mon_line_to_you(1);                    /* nonzero if you are adjacent */

    speed = monster_speed(mtmp);
    tmp = rn2(20);
    if (tmp < speed) {
        int skip = 0;
        if (dir != 0 && (mtmp->mb4 & MB4_MODE_MASK) != 1 &&
            (mtmp->mb5 & MB5_MSTAT_MASK) != MSTAT_FLEE) {
            if (rn2((mtmp->mb4 & MB4_INVIS) ? 2 : 15) != 0)
                skip = 1;
        }
        if (!skip && m_move()) {
            if (monster_speed(mtmp) < 0x15)
                return;
            dir = mon_line_to_you(1);
        }
    }

    /* attack */
    ap = &attk_tab[attk_index(&mtmp->mdat)];
    if (((mtmp->mb5 & MB5_PEACE_MASK) >> 2) == 0 && dir != 0 &&
        AT_SIDES(*ap) != 0 &&
        (u_invisible == 0 || rn2(8) == 0) && u_swallow == 0) {
        int fought = is_fought(mtmp);

        hit_flag = 0;
        hit_count = 0;
        if (u_confuse_etc == 0 && (run_mode < 4 || !fought))
            nomul(0);

        do {
            const unsigned short *cur = ap;
            int dmg;

            more = *cur & AT_MORE;
            if ((*cur & AT_EFFECT_HIT) || (*cur & AT_EFFECT_IFHIT))
                ap++;                     /* ap now addresses the effect-function word */
            dmg = d(AT_DICE(*cur), AT_SIDES(*cur));
            if (mhitu_roll(mtmp->mdat.mhd, dmg, 1) != 0) {
                if (*cur & AT_SETHIT)
                    hit_flag |= 1;
                if (*cur & AT_CLRHIT)
                    hit_flag &= 1;
                if ((*cur & AT_EFFECT_HIT) && !(mtmp->mb4 & MB4_CANCELLED)) {
                    if (pending)
                        call_effect(pending);
                    pending = *ap;
                }
            }
            if ((*cur & AT_EFFECT_IFHIT) && hit_flag != 0 && !(mtmp->mb4 & MB4_CANCELLED)) {
                if (pending)
                    call_effect(pending);
                pending = *ap;
            }
            if ((*cur & AT_MORE_IF_HIT) && hit_flag != 0)
                more++;
            ap++;
        } while (more != 0);

        if (hit_count == 0) {
            if (run_mode < 4 || !is_fought(mtmp))
                monnam("%s%s misses", mtmp);
        } else {
            mhit();
            if (pending)
                call_effect(pending);
            if (u_hp < 1)
                killer = mtmp->mdat.mname;
        }
        if (run_mode == 4 && u_hp < (u_hpmax >> 2)) {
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

    if (u_swallow != 0)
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
        redraw_flags |= 0x20;
    } else if (o == uarm) {
        u_ac -= uarm->otyp + obj_spe(o);
        uarm = NULL;
        redraw_flags |= 0x20;
    } else if (o == uleft) {
        uleft = NULL;
        ringoff_effects(o);
    } else if (o == uright) {
        uright = NULL;
        ringoff_effects(o);
    }
    if (o == uwep)
        uwep = NULL;
    if (o->ofl & 0x40)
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

    if (!(levl[mtmp->mpos].fl & CF_SEEN))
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
        if (u_swallow != 0) {
            m->mpos = 0;
            u_swallow = 0;
            doredraw();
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
    } while (m->mpos == 0 && (levl[p].fl & CF_SEEN));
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
        hi_a = a + 22;
        c = c + 24;
        dd = dd - 22;
        lo_b = b - 24;
        for (q = lo_b; q <= hi_a; q += 23)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        for (q = dd; q <= c; q += 23)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        for (q = b - 23; q < dd; q++)
            if (m_cellcheck(q) == 0)
                cand[n++] = q;
        for (q = a + 23; q < c; q++)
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
    m->mb4 &= 0xf3;                        /* clears sinv and invis */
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
    if (m->mdat.mflags & MF_ATTKFN_INIT)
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
        if (special_level == 0 && rn2(3) != 0) {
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
    m->mw1c = 0;
    m->mb5 = 0;
    m->mb4 = 0;
    m->data = pm;
    memcpy(&m->mdat, pm, sizeof(struct permonst));
    m->nmon = fmon;
    fmon = m;
    hp = (pm->mhd == 0) ? rnd(4) : d(pm->mhd, 8);
    m->orig_hp = hp;
    m->mhp = hp;
    if (m->mdat.mflags & MF_ATTKFN_INIT) {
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
#define GRAVE_MAX 8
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
    unsigned char mb4 = m->mb4;
    unsigned char mlet = m->mdat.mlet;
    struct monst **pp;

    if (m->mw1c != 0) {
        struct gen *g;
        for (g = gold_list; g; g = g->ngen)
            if (g->gpos == p)
                break;
        if (g == NULL) {
            g = alloc(sizeof(struct gen));
            memset(g, 0, sizeof *g);
            g->ngen = gold_list;
            g->gpos = p;
            g->gflag = m->mw1c;            /* gold amount lives in the word at +4 */
            set_gold_list(g);
        } else {
            g->gflag += m->mw1c;
        }
        if (!(levl[p].fl & CF_SEEN))
            levl[p].fl |= CF_MEMOBJ;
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
        if (u_pos == p || !(levl[p].fl & CF_SEEN))
            levl[p].fl |= CF_MEMOBJ;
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

    if (!(mb4 & MB4_ONMEM)) {
        if (levl[p].scrsym == mlet || (mb4 & MB4_CHAM))
            show_background(p);
    } else {
        set_glyph(p, ' ');
    }
}
