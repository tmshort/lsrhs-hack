/* hack.move.c -- module m7 of the HACK.EXE reconstruction (code 0xa665-0xbbda).
 *
 *   domove        EXE fa665   move / run / fight one step; door+room entry effects; traps
 *   room timers   EXE fb839 (explosion), fb93c (boulder), fba2e (monster summon), fb492 (sliding wall)
 *   rhack         EXE fba8a   read one command key and dispatch through cmdtab[]
 *
 * Conventions used here (see analysis/NOTES.md and NOTES_m7.md):
 *   - A position is a pos_t (index into levl[]); the EXE used the DS address of the 2-byte cell.
 *     `p + dirs[d]` therefore replaces `p + dirs[d]*2` in the decompilation.
 *   - Cell flag byte (levl[p].fl), as far as this module can tell:
 *       fl & 7   terrain: 0 solid rock, 1 corner, 2/3 wall, 4 door (closed/lockable), 5 doorway,
 *                6 corridor, 7 room floor
 *       0x08     cell is not drawn by the generic redraw
 *       0x10     lit
 *       0x20     seen / remembered
 *       0x40     "dirty" (screen update pending)
 *       0x80     not yet displayed
 *   - Room special types (struct room.fl at +0x16) are named ROOM_* below.
 *   - The DS globals of hack.h are used under role names through the #defines below.
 */
#include "hack.h"
#include "port.h"
#include <stdint.h>

/* ------------------------------------------------------------------------------------------------
 * Role names for hack.h globals (the generated names are placeholders).
 * ------------------------------------------------------------------------------------------------ */
#define u_trap_turns   gv_4898   /* DS:4898 turns left stuck in a pit / bear trap */
#define u_trap_is_pit  gv_489a   /* DS:489a 0 = bear trap, 1 = pit (selects the message) */
#define u_swallowed    gv_489c   /* DS:489c nonzero: you are held/engulfed by u_stuck; moves attack it */
#define u_confused     gv_48a0   /* DS:48a0 confusion timer flag (potion 'You feel less confused now.') */
#define u_invisible    gv_48a2   /* DS:48a2 invisibility flag (timer msg 'You are no longer invisible.') */
#define u_blind        gv_48a4   /* DS:48a4 blindness flag */
#define u_bold         gv_48ae   /* DS:48ae set with confusion by potion 1; makes a bumped monster get fought */
#define u_lit          gv_4884   /* DS:4884 you carry a light / see in the dark */
#define u_str          gv_488a   /* DS:488a strength (door-unlock chance) GUESS */
#define u_dir          gv_48d6   /* DS:48d6 current direction delta (dirs[] units) */
#define run_mode       gv_4850   /* DS:4850 0 walk, 1 move, 2 run, 3 walk-run, 4 fight, 5 kill */
#define moved_flag     gv_4852   /* DS:4852 set once the first step of a command succeeded */
#define moving         gv_484e   /* DS:484e nonzero: the turn is used up (monsters move) */
#define shop_visits    gv_4892   /* DS:4892 shop-entry counter (nonzero while inside a shop) */
#define shop_leave     gv_4772   /* DS:4772 first word of level trailer; set to -1 when leaving unpaid */
#define last_key       gv_48ce   /* DS:48ce last key typed */
#define shop_goods     gv_477e   /* DS:477e list of objects the shopkeeper is owed for */
#define explosion_save gv_48bc   /* DS:48bc selects explosion damage dice (8d8 vs 2d8) GUESS */
/* hack.h swapped these three: option 'passgo' lives at DS:4854, 'take' at DS:4858 (see f5012). */
#define opt_passgo_real opt_passgo    /* DS:4854 */
#define opt_take_real   opt_take      /* DS:4858 */
/* hack.h also swapped the object lists: DS:4604 holds GOLD piles, DS:4608 holds floor OBJECTS. */
#define gold_list  fgold
#define floor_list fobj

/* ------------------------------------------------------------------------------------------------
 * Names for functions of other modules (current names in proto_mN.h; change here if renamed).
 * ------------------------------------------------------------------------------------------------ */
#define nomul(n)             nomul(n)           /* EXE f4bf9: stop running / set multi (m3) */
#define dir_to_mon(n)        mon_line_to_you(n)           /* EXE f4d75: dirs[] entry that leads from mtmp to you (m3) */
#define teleport_you()       tele()              /* EXE f582b (m3, mis-named tele): random teleport */
#define place_you_random()   teleds_random()            /* EXE f5881 (m3): put you on a random free floor cell */
#define thitu(lev, dam)      mhitu_roll(lev, dam, 1) /* EXE f3d9e (m2); the EXE passed a DS address (!= 0) as count_hit */
#define launch_ray(a,b,c,d)  buzz(a, b, c, d)     /* EXE f2c11 (m2): (kind, from, delta, range) */
#define place_monster(m)     mnexto(m)            /* EXE f8aca (m5) */
#define mon_moved_cell(m)    mon_display(m)       /* EXE f8e54 (m5) */
#define mon_crushed(m)       rloc(m)              /* EXE f8a26 (m5) */
#define mon_killed(m)        delmon(m)            /* EXE f8ef6 (m5) */
#define cell_set_glyph(p, g) set_glyph(p, g)      /* EXE fd278 (m8) */
#define cell_mark_dirty(p)   mark_cell_dirty(p)   /* EXE fd28b (m8) */
#define show_cell_lit(p)     newsym(p)            /* EXE fd4cf (m8) */
#define cell_redraw(p)       show_background(p)   /* EXE fd748 (m8) */
#define cell_glyph(p)        back_to_glyph(p)     /* EXE fd5eb (m8) */
/* m8 declares these callbacks as void; m9's prl1 wants int (*)(pos_t): thin wrappers */
static int cell_unlit_cb(pos_t p) { maybe_unsee(p); return 0; }   /* EXE fd791 */
static int cell_lit_cb(pos_t p) { newsym(p); return 0; }          /* EXE fd4cf */
#define apply_line(p, d, cb) prl1(p, d, cb)       /* EXE fe051 (m9) */
#define unlight_room(p, f)   vision_off(p, f)     /* EXE fe207 (m9) */
#define light_room_you()     vision_on()          /* EXE fe353 (m9) */
#define shop_forget_debt()   shop_walk_out()      /* EXE fe73a (m9) */
#define clear_msg_area()     clear_dirty_rect()   /* EXE fdab9 (m9) */

/* room special types (struct room.fl) */
enum {
    ROOM_ORDINARY = 0,
    ROOM_SHOP = 1,         /* 'Welcome to %s's %s.' */
    ROOM_WALLS = 2,        /* sliding walls close in when you leave by a door */
    ROOM_LOCK_ENTRY = 3,   /* locks the door you came in by ('You hear a click.') */
    ROOM_LOCK_EXIT = 4,    /* locks doors you walk onto from inside */
    ROOM_COLORS = 5,       /* painted in strange colors / 'strangely happy to be out' */
    ROOM_BOMB = 6,         /* smells funny; explosion timer */
    ROOM_SMELLY = 7,
    ROOM_BOULDER = 8,      /* evil; boulder timer */
    ROOM_SUMMON = 9,       /* monster-summoning timer */
    ROOM_VANISH = 10,      /* doors turn into wall when you leave */
    ROOM_HAPPY = 11        /* 'You feel unusually happy.' / sad on leaving */
};
#define ROOM_NDOORS 6      /* room.w[0..5] = door cells, room.w[6] = bitmask of locked doors */
#define room_locks w[6]

/* trap types (struct gen.gflag & 0xfeff); bit 0x100 = already discovered */
enum { TR_TRAPDOOR, TR_WATER, TR_SLEEPGAS, TR_BEARTRAP, TR_ARROW, TR_DART, TR_TELEP, TR_PIT,
       TR_ROCK, TR_MONSTER };
#define TRAP_SEEN 0x100

#define CMDWORD(c) ((unsigned)(c)->arg | ((unsigned)(c)->key << 8))

/* ------------------------------------------------------------------------------------------------
 * File-local helpers
 * ------------------------------------------------------------------------------------------------ */
/* DS:26b2 -- the command executed last (rhack repeats it while multi != 0) */
static struct cmd *last_cmd;


/* DS:1bc4 -- triangular numbers 1,3,6,10,... used for trap damage dice counts */
static const int tri[10] = { 1, 3, 6, 10, 15, 21, 28, 36, 45, 55 };

/* DS:1bbc -- glyphs that do not stop a walk-run: light shade, box-drawing walls/corners */
static const unsigned char run_ok_glyphs[] = { 0xb0, 0xb3, 0xc4, 0xda, 0xbf, 0xc0, 0xd9, 0 };

/* DS:1c58 -- run-around-corner table indexed by a 4-bit mask of passable neighbours:
 * 1 = cell -23 (west), 2 = +23 (east), 4 = +1 (south), 8 = -1 (north).  A single set bit gives the turn. */
static const int corner_dir[16] = { 0, -23, 23, 0, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0 };

/* DS:2698 -- object classes accepted by getobj() for command argument 1..9 */
static const char *const getobj_classes[10] = {
    0, "-", "+", "]", "%", "!", "?", "(", "/", "=/?!"
};

/* bounds-safe reads of the flag/glyph bytes (the EXE read whatever lay in DS) */
static unsigned cell_fl(pos_t p)
{
    return (p >= 0 && p < NCELLS) ? levl[p].fl : 0;
}
static unsigned cell_ch(pos_t p)
{
    return (p >= 0 && p < NCELLS) ? levl[p].scrsym : 0;
}
#define CTYPE(p) (cell_fl(p) & 7)

/* EXE f546 (lib_find_by_pos) specialised per list type */
static struct monst *mon_at(pos_t p)
{
    struct monst *m;
    for (m = fmon; m; m = m->nmon)
        if (m->mpos == p) return m;
    return NULL;
}
static struct obj *obj_at(pos_t p)   /* floor objects (DS:4608 list) */
{
    struct obj *o;
    for (o = (struct obj *)floor_list; o; o = o->nobj)
        if (o->opos == p) return o;
    return NULL;
}
static struct gen *gen_at(struct gen *head, pos_t p)
{
    struct gen *g;
    for (g = head; g; g = g->ngen)
        if (g->gpos == p) return g;
    return NULL;
}

/* EXE f560 + f514: unlink a singly linked node (first member = next pointer) and free it.
 * headaddr is the address of the list-head pointer; memcpy keeps this independent of the node type. */
static void list_unlink_free(void *headaddr, void *node)
{
    void *cur, *next;
    memcpy(&cur, headaddr, sizeof cur);
    memcpy(&next, node, sizeof next);
    if (cur == node) {
        memcpy(headaddr, &next, sizeof next);
    } else {
        while (cur) {
            void *nx;
            memcpy(&nx, cur, sizeof nx);
            if (nx == node) {
                memcpy(cur, &next, sizeof next);
                break;
            }
            cur = nx;
        }
    }
    free(node);
}


/* index of room r in rooms[] (timer callbacks carry an int, not a pointer) */
static int room_index(const struct room *r) { return (int)(r - rooms); }

/* EXE f8cdb/f8aca pair: create a random monster, repeating while the new head monster is unplaced */
static void make_random_monster(void)
{
    do {
        makemon(0);
    } while (fmon->mpos != 0);
    place_monster(fmon);
}

/* Monsters with mflags&8 have a "bump" hook: the EXE did `(*(code*)DS[attk-2])(1)` with mtmp = monster.
 * m6 resolves the hook from the word in front of mdat.attk. */
static void call_special_attack(struct monst *m)
{
    mattk_fn_t hook = mattk_hook_of(m);
    mtmp = m;
    if (hook != NULL)
        ((int (*)(int))hook)(1);
}

/* gv_1c56 holds the fight target; make sure it still names a live monster. */
static struct monst *fight_target_mon(void)
{
    struct monst *m;
    for (m = fmon; m != NULL; m = m->nmon)
        if (m == gv_1c56)
            return m;
    return NULL;
}

/* "It moved!" -- the monster you were fighting is no longer at the target cell (shared by two paths) */
static void fight_target_gone(void)
{
    moving = 0;
    if (run_mode == 5 && u_confused == 0) {
        struct monst *target = fight_target_mon();
        if (target != NULL) {   /* GUESS: the EXE used the (possibly dangling) pointer unchecked */
            mtmp = target;
            u_dir = -dir_to_mon(1);
            if (u_dir != 0)
                return;
        } else {
            u_dir = 0;
        }
    }
    multi = 0;
    pline("It moved!");
}

/* ------------------------------------------------------------------------------------------------
 * Traps: what happens when you step on one (tail of domove).  trap->gflag low byte = type.
 * ------------------------------------------------------------------------------------------------ */
static void spring_trap(pos_t newpos, struct gen *trap)
{
    unsigned type;
    int i, n;

    nomul(0);
    type = trap->gflag & 0xfeff;
    if ((trap->gflag & TRAP_SEEN) != 0 && rn2(6) == 0) {
        pline("You escape a%s.", trapname[type]);
        return;
    }
    trap->gflag |= TRAP_SEEN;
    if (u_invisible != 0)
        cell_redraw(newpos);

    switch (type) {
    case TR_TRAPDOOR:
        pline("You fall through a trap door!");
        unlight_room(u_pos, 1);
        clear_msg_area();
        do {
            savelev();
            dlevel++;
            getlev();
            u_hp -= rnd(8);
            levl[xupstair].scrsym = 0x3c;   /* '<' */
            if (xdnstair == 0) break;
        } while (rn2(4) == 0);
        redraw_flags |= 4;
        if (u_hp < 1) u_hp = 1;
        place_you_random();
        doredraw();
        pline("You fell through a trap door!");
        break;
    case TR_WATER:
        pline("You are drenched by several gallons of water.");
        if (rn2(3) == 0) rust();
        break;
    case TR_SLEEPGAS:
        pline("A cloud of gas puts you to sleep!");
        nomul(-d(dlevel / 10 + 1, 8));
        break;
    case TR_BEARTRAP:
        n = d(tri[dlevel / 5], 4);
        u_trap_is_pit = 0;
        u_trap_turns = n + 1 + dlevel / 5;
        pline("A bear trap closes on your foot!");
        break;
    case TR_ARROW:
        n = d(tri[dlevel / 6], 6);
        if (thitu(16, n) == 0) {
            pline("You duck an arrow!");
        } else {
            pline("An arrow shot you!");
            if (u_hp < 1) killer = "arrow";
        }
        break;
    case TR_DART:
        n = d(dlevel / 5 + 1, 3);
        if (thitu(16, n) == 0) {
            pline("A dart wizzes by you and vanishes!");
        } else {
            pline("You get hit by a dart!");
            if (rn2(6 - dlevel / 10) == 0) poisoned("dart");
            if (u_hp < 1) killer = "dart";
        }
        break;
    case TR_TELEP:
        teleport_you();
        break;
    case TR_PIT:
        i = rn2(dlevel / 7 + 1);
        pline("You fall into a pit!");
        n = d(i + 1, 6);
        u_trap_is_pit = 1;
        u_trap_turns = i + 1 + n;
        n = d(tri[i], 6);
        redraw_flags |= 4;
        u_hp -= n;
        if (u_hp < 1) killer = "pit";
        break;
    case TR_ROCK:
        /* Behaviour differs from HACK.EXE here (deliberately):
         * The EXE (f65 domove, 0xb3c1) calls rn2(u_ac >> 2).  For an armor class of 0..3 -- decent armor -- that is
         * rn2(0), i.e. an 8086 `div` by zero: DOS reports "Divide overflow" and the game dies on the spot.  Anyone
         * wearing good armor who stepped on this trap crashed the original.  Here rn2(0) is defined to return 0, so
         * the trap simply hits ("A boulder hits you on the head.") instead of crashing.  For AC >= 4 (and for
         * negative AC, see rn2()) the behaviour is identical to the EXE.  Found by comparing screen-for-screen runs
         * of the EXE and this code (see analysis/NOTES_integration.md). */
        if (rn2(u_ac >> 2) == 0) {
            pline("A boulder hits you on the head.");
            i = rn2(dlevel / 6 + 1);
            n = d(tri[i], 8);
            redraw_flags |= 4;
            u_hp -= n;
            if (u_hp < 1) killer = "rock";
        } else {
            pline("A boulder bounces off your armor!");
        }
        break;
    case TR_MONSTER:
        pline("Blat.");
        for (n = rn1(2, (dlevel >> 4) + 1); n != 0; n--)
            make_random_monster();
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------------------------------------
 * Entering a door cell: lock check, then room-entry effects (first door of a room).
 * `room` is the room of the door; `to_type` = terrain type of the target cell (4 or 5).
 * Returns 0 if the move is blocked (locked door), 1 otherwise.
 * ------------------------------------------------------------------------------------------------ */
static int enter_door(pos_t newpos, unsigned to_type)
{
    struct room *room;
    int idx;
    unsigned bit;

    room = u_room ? u_room : roomat(newpos);
    if (room == NULL)       /* GUESS: the EXE would have followed a null pointer here */
        return 1;
    for (idx = 0; idx < ROOM_NDOORS && room->w[idx] != newpos; idx++)
        ;
    bit = 1u << (idx & 0x1f);

    if (((unsigned)room->room_locks & bit) != 0) {
        if (moved_flag != 0) nomul(0);
        if (rn2(0x1c - u_str) != 0) {
            pline("The door is locked.");
            return 0;
        }
        pline("The door WAS locked.");
        room->room_locks = (int)((unsigned)room->room_locks & ~bit);
    }

    if (u_room == NULL) {
        if (room->fl != ROOM_ORDINARY) {
            switch (room->fl) {
            case ROOM_SHOP:
                pline("Welcome to %s's %s.", shk_name, shk_type);
                shop_visits++;
                break;
            case ROOM_LOCK_ENTRY:
                if (to_type == 4) {
                    pline("You hear a click.");
                    room->room_locks = (int)((unsigned)room->room_locks | bit);
                }
                break;
            case ROOM_COLORS:
                if (u_blind == 0 && (u_lit != 0 || (cell_fl(newpos) & 0x10) != 0))
                    pline("This room is painted in strange colors.");
                break;
            case ROOM_BOMB:
                start_timer(rn1(20, 10), TIMER_FN(room_explode), room_index(room), 0, 0);
                /* fall through */
            case ROOM_SMELLY:
                pline("This room smells funny.");
                break;
            case ROOM_BOULDER:
                pline("There's something evil here...");
                start_timer(rn1(10, 10), TIMER_FN(room_boulder), room_index(room), 0, 0);
                break;
            case ROOM_SUMMON:
                start_timer(10, TIMER_FN(room_summon), room_index(room), 0, 0);
                break;
            case ROOM_HAPPY:
                pline("You feel unusually happy.");
                break;
            default:
                break;
            }
        }
        u_room = room;
    } else if (u_room->fl == ROOM_LOCK_EXIT && to_type == 4) {
        pline("You hear a click.");
        u_room->room_locks = (int)((unsigned)u_room->room_locks | bit);
    }
    return 1;
}

/* Leaving a door cell (old cell type 4/5) towards `to_type`: room-exit effects. */
static void leave_door(unsigned from_type, unsigned to_type, int entering_door)
{
    int i;
    int rtype;

    if (u_room == NULL)     /* GUESS: EXE dereferenced a null u_room here; cannot happen in play */
        return;
    rtype = u_room->fl;

    if (to_type == 6) {
        if (rtype == ROOM_HAPPY) {
            pline("You feel rather sad now.");
        } else if (rtype == ROOM_COLORS) {
            pline("You feel strangely happy to be out of this room.");
        } else if (rtype == ROOM_SHOP) {
            shop_visits = 0;
            if (shop_goods != 0) {
                pline("You escaped without paying!");
                shop_leave = -1;
                shop_forget_debt();
            }
        }
        u_room = NULL;
    } else if (rtype == ROOM_VANISH) {
        if (!entering_door) {
            /* doors of the room turn into wall; the loop in the EXE ran up to w[6] inclusive,
             * which only matters for a room with six doors (GUESS: stop at w[5]) */
            for (i = 0; i < ROOM_NDOORS && u_room->w[i] != 0; i++) {
                pos_t dp = u_room->w[i];
                unsigned fl = levl[dp].fl;
                if ((fl & 7) == 4) {
                    levl[dp].fl = (unsigned char)((fl & 0xf8) | 3);
                    if ((fl & 8) == 0)
                        levl[dp].scrsym = (unsigned char)cell_glyph(dp);
                    else
                        cell_redraw(dp);
                }
            }
        }
    } else if (rtype == ROOM_WALLS) {
        if (from_type == 4)
            u_room->room_locks = 0xffff;
        start_timer(10, TIMER_FN(room_slide_walls), room_index(u_room), 0, 0);
    }
}

/* ------------------------------------------------------------------------------------------------
 * Running: after a successful step, decide whether a run should stop (EXE fa665 middle part).
 * ------------------------------------------------------------------------------------------------ */
static void run_stop_checks(pos_t newpos, unsigned to_type, int entering_door)
{
    static const struct { int dir, perp, diag; } side[4] = {
        { 1, 23, 0 }, { 23, 1, 0 }, { 24, 22, 1 }, { 22, 24, 1 }
    };
    int adir, perp = 0, diag = 0, k;

    if (entering_door) nomul(0);
    if (xupstair == newpos || newpos == xdnstair) nomul(0);

    if (u_blind != 0 || (u_lit == 0 && (cell_fl(newpos) & 0x10) == 0))
        return;

    /* perpendicular step and "diagonal" flag for the current direction */
    adir = u_dir < 0 ? -u_dir : u_dir;
    for (k = 0; k < 4; k++)
        if (side[k].dir == adir) { perp = side[k].perp; diag = side[k].diag; break; }

    if (run_mode == 3) {
        if ((cell_fl(newpos + u_dir) & 0x80) == 0 && (cell_fl(newpos + perp) & 0x80) == 0 &&
            (cell_fl(newpos - perp) & 0x80) == 0) {
            unsigned char c[5];
            const unsigned char *cp;
            int n;
            c[0] = (unsigned char)cell_ch(newpos + u_dir);
            c[1] = (unsigned char)cell_ch(newpos + perp);
            c[2] = (unsigned char)cell_ch(newpos - perp);
            c[3] = (unsigned char)cell_ch(newpos + ((u_dir + perp) >> diag));
            c[4] = (unsigned char)cell_ch(newpos + ((u_dir - perp) >> diag));
            cp = c;
            n = 5;
            if (c[0] == cell_ch(newpos)) { n = 4; cp = &c[1]; }
            for (; n > 0; n--, cp++) {
                if (*cp != 0) {
                    int found = 0;
                    const unsigned char *g;
                    for (g = run_ok_glyphs; *g != 0; g++)
                        if (*g == *cp) found++;
                    if (found == 0) {
                        nomul(0);
                        break;
                    }
                }
            }
        } else {
            nomul(0);
        }
    } else {
        unsigned t1 = CTYPE(newpos - perp);
        unsigned t2 = CTYPE(newpos + perp);
        if (opt_passgo_real != 0 && to_type == 6 && CTYPE(newpos + u_dir) > 3 && (t1 > 3 || t2 > 3))
            nomul(0);
        if (to_type == 7 && (t1 == 4 || t1 == 5 || t2 == 4 || t2 == 5))
            nomul(0);
    }
}

/* ------------------------------------------------------------------------------------------------
 * domove -- EXE fa665.  Called for every movement command (cmdtab arg 0x10..0x50), also for each
 * repeat step of a run (via rhack).
 * ------------------------------------------------------------------------------------------------ */
int domove(void)   /* EXE fa665 */
{
    pos_t oldpos, newpos;
    struct monst *mon;
    struct gen *trap, *g;
    unsigned from_type, to_type;
    int entering_door, leaving_door;

    /* stuck in a pit or bear trap */
    if (u_trap_turns != 0) {
        pline(u_trap_is_pit == 0 ? "You are caught in a beartrap." : "You are still in a pit.");
        u_trap_turns--;
        return 0;
    }
    /* swallowed / held: every move is an attack on the holder */
    if (u_swallowed != 0) {
        attack(u_stuck, uwep);
        multi = 0;
        return 0;
    }
    if (u_confused != 0)
        u_dir = dirs[rn2(8)];

    oldpos = u_pos;
    newpos = oldpos + u_dir;
    if (u_stuck != NULL && newpos != u_stuck->mpos) {
        monnam("You cannot escape from %s%s!", u_stuck);
        multi = 0;
        return 0;
    }

    /* a monster in the way */
    mon = mon_at(newpos);
    if (mon != NULL) {
        if (run_mode < 4) {
            if (u_bold == 0 || moved_flag != 0) {
                multi = 0;
            } else {
                run_mode = 5;
                multi = 0x50;
                gv_1c56 = mon;
            }
        } else if (mon != gv_1c56) {
            fight_target_gone();
            return 0;
        }
        if (moved_flag != 0) {
            show_you();
            if (cell_ch(mon->mpos) == mon->mdat.mlet) {
                moving = 0;
                return 0;
            }
        }
        if ((mon->mdat.mflags & 8) != 0) {
            mtmp = mon;
            call_special_attack(mon);
            return 0;
        }
        if (attmon_to_hit(mon, uwep, 0) != 0)
            attack(mon, uwep);
        return 0;
    }

    /* fighting a monster that has since moved away */
    if (run_mode > 3) {
        fight_target_gone();
        return 0;
    }

    /* running stops in front of a known trap */
    trap = gen_at(ftrap, newpos);
    if (trap != NULL && (trap->gflag & TRAP_SEEN) != 0 && moved_flag != 0) {
        run_mode = 0;
        multi = 0;
        show_you();
        if (u_confused == 0) moving = 0;
        return 0;
    }

    from_type = CTYPE(oldpos);
    to_type = CTYPE(newpos);

    /* target is solid: possibly follow a corridor bend ('passgo'), else stop */
    if (to_type < 4) {
        if (opt_passgo_real != 0 && from_type == 6 && multi != 0 && moved_flag != 0) {
            unsigned mask = 0;
            if (u_dir != 23 && CTYPE(oldpos - 23) > 3) mask |= 1;
            if (u_dir != -23 && CTYPE(oldpos + 23) > 3) mask |= 2;
            if (u_dir != -1 && CTYPE(oldpos + 1) > 3) mask |= 4;
            if (u_dir != 1 && CTYPE(oldpos - 1) > 3) mask |= 8;
            u_dir = corner_dir[mask];
            if (u_dir != 0) {
                moving = 0;
                if (multi < 0x50) multi++;
                return 0;
            }
        }
        run_mode = 0;
        multi = 0;
        if (moved_flag != 0) show_you();
        if (u_confused == 0) moving = 0;
        return 0;
    }

    entering_door = (to_type == 4 || to_type == 5);
    leaving_door = (from_type == 4 || from_type == 5);

    if (entering_door) {
        if (!enter_door(newpos, to_type))
            return 0;
    }
    if (leaving_door)
        leave_door(from_type, to_type, entering_door);

    /* the move itself */
    u_pos = newpos;
    pos2xy(newpos);
    u_oldx = cx;
    u_oldy = cy;
    moved_flag = 1;

    if (run_mode > 1)
        run_stop_checks(newpos, to_type, entering_door);

    /* redraw: where you were and where you are */
    if (cell_ch(oldpos) == 1)
        cell_redraw(oldpos);

    if (u_blind == 0) {
        if (u_lit != 0) {
            apply_line(newpos + u_dir, u_dir, cell_lit_cb);
            apply_line(oldpos - u_dir, -u_dir, cell_unlit_cb);
        }
        if ((cell_fl(oldpos) & 0x10) == 0) {
            if ((cell_fl(newpos) & 0x10) == 0) {
                if (u_lit != 0 && entering_door) {
                    show_cell_lit(newpos - 23);
                    show_cell_lit(newpos + 23);
                    show_cell_lit(newpos - 1);
                    show_cell_lit(newpos + 1);
                }
            } else {
                light_room_you();
            }
        } else if ((cell_fl(newpos) & 0x10) == 0) {
            unlight_room(oldpos, 1);
            if (u_lit != 0) {
                apply_line(newpos - u_dir, -u_dir, cell_lit_cb);
                apply_line(newpos + u_dir, u_dir, cell_lit_cb);
            }
        }
    }
    if (u_blind != 0 || (u_lit == 0 && (cell_fl(oldpos) & 0x10) == 0)) {
        unsigned fl = levl[oldpos].fl;
        levl[oldpos].fl = (unsigned char)(fl & 0xdf);
        if ((fl & 8) == 0)
            cell_mark_dirty(oldpos);
    }
    if (multi < 2)
        show_you();

    /* gold on the floor */
    g = gen_at(gold_list, newpos);
    if (g != NULL) {
        unsigned amt = g->gflag;
        unsigned lo;
        pline("%u gold pieces.", amt);
        lo = (u_score_lo & 0xffff) + amt;
        if (lo > 0xffff) u_score_hi++;
        u_score_lo = lo & 0xffff;
        u_gold = (u_gold + amt) & 0xffff;
        redraw_flags |= 2;
        list_unlink_free(&gold_list, g);
        nomul(0);
        if (u_invisible != 0)
            cell_redraw(newpos);
    }
    /* objects on the floor */
    if (obj_at(newpos) != NULL) {
        nomul(0);
        if (opt_take_real != 0)
            pickup();
    }

    /* traps */
    if (trap == NULL)
        return 0;
    nomul(0);
    spring_trap(newpos, trap);
    return 0;
}

/* ------------------------------------------------------------------------------------------------
 * Room timers.  start_timer() stores (fn, arg); arg is the room's index in rooms[].
 * ------------------------------------------------------------------------------------------------ */

/* EXE fb492 -- sliding wall room: one wall of the room closes in by one step per call. */
void room_slide_walls(int ri)   /* EXE fb492 */
{
    struct room *room = &rooms[ri];
    pos_t a, b, c, dd;          /* interior corners: (lx+1,ly+1) (lx+1,hy-1) (hx-1,ly+1) (hx-1,hy-1) */
    pos_t start, stop, far_end;
    int step, adv;
    unsigned char wallch;
    pos_t door0 = room->w[0];

    if (u_room == room) {
        pline("You hear a loud grinding noise.");
        nomul(0);
    } else {
        pline("You hear a distant noise");
    }

    a = XY2POS(room->lx + 1, room->ly + 1);
    b = XY2POS(room->lx + 1, room->hy - 1);
    c = XY2POS(room->hx - 1, room->ly + 1);
    dd = XY2POS(room->hx - 1, room->hy - 1);

    if (CTYPE(door0 + 1) == 7) {            /* door in the top wall: bottom wall rises */
        step = 23; adv = -1; wallch = 0xc4;
        start = b; stop = a; far_end = dd;
    } else if (CTYPE(door0 - 1) == 7) {     /* door in the bottom wall: top wall descends */
        step = 23; adv = 1; wallch = 0xc4;
        start = a; stop = b; far_end = c;
    } else if (CTYPE(door0 + 23) == 7) {    /* door in the left wall: right wall moves left */
        step = 1; adv = -23; wallch = 0xb3;
        start = c; stop = a; far_end = dd;
    } else {                                /* door in the right wall: left wall moves right */
        step = 1; adv = 23; wallch = 0xb3;
        start = a; stop = c; far_end = b;
    }

    /* skip over wall segments that already moved */
    for (; CTYPE(start) == 2 && start != stop; start += adv)
        far_end += adv;
    if (start != stop)
        start_timer(10, TIMER_FN(room_slide_walls), ri, 0, 0);

    for (; start != far_end + step; start += step) {
        unsigned fl = levl[start].fl;
        struct gen *g;
        struct obj *o;
        struct monst *m;

        levl[start].fl = (unsigned char)((fl & 0xf8) | 2);
        if ((fl & 0x20) == 0)
            levl[start].fl |= 0x80;
        else
            cell_set_glyph(start, wallch);

        /* objects are pushed ahead of the wall; those crushed against the far wall vanish */
        o = obj_at(start);
        if (o != NULL) {
            pos_t np = o->opos + adv;
            unsigned char glyph = (unsigned char)o->olet;
            o->opos = np;
            if (CTYPE(np) != 7)
                list_unlink_free(&floor_list, o);   /* GUESS: display below uses the saved values */
            if ((cell_fl(np) & 0x20) == 0)
                levl[np].fl |= 0x80;
            else
                cell_set_glyph(np, glyph);
        }
        m = mon_at(start);
        if (m != NULL) {
            m->mpos += adv;
            if (CTYPE(m->mpos) == 7)
                mon_moved_cell(m);
            else
                mon_crushed(m);
        }
        g = gen_at(gold_list, start);
        if (g != NULL)
            list_unlink_free(&gold_list, g);
        g = gen_at(ftrap, start);
        if (g != NULL)
            list_unlink_free(&ftrap, g);

        if (u_pos == start) {
            unsigned fl2;
            m = mon_at(start + adv);
            if (m != NULL)
                mon_crushed(m);
            if ((cell_fl(u_pos) & 0x10) == 0)
                apply_line(u_pos - adv, -adv, cell_unlit_cb);
            u_pos += adv;
            fl2 = cell_fl(u_pos);
            if ((fl2 & 0x10) == 0 || (fl2 & 7) == 5)
                apply_line(u_pos + adv, adv, cell_lit_cb);
            if ((cell_fl(u_pos) & 7) < 5) {
                u_hp = -1;
                killer = "sliding wall";
            }
            pos2xy(u_pos);
            u_oldx = cx;
            u_oldy = cy;
            show_you();
        }
    }
}

/* EXE fb839 -- explosive room: if you are inside carrying a lit amulet-class object, everything
 * in the room is blown up.  The check counts '"' objects with flag 0x40 in your inventory. */
void room_explode(int ri)   /* EXE fb839 */
{
    struct room *room = &rooms[ri];
    struct obj *o;
    struct monst *m, *next;
    int count = 0, dmg;

    if (u_room != room)
        return;
    for (o = invent; o != NULL; o = o->nobj)
        if (o->olet == '"' && (o->ofl & 0x40) != 0)
            count++;
    if (count == 0)
        return;

    pline("You are engulfed in a huge explosion.");
    for (m = fmon; m != NULL; m = next) {
        next = m->nmon;
        if (roomat(m->mpos) == room) {
            if ((m->mdat.mflags & 0x2000) != 0)
                m->mhp -= d(8, 8);
            if ((m->mdat.mflags & 0x1000) != 0)
                m->mhp -= d(4, 8);
            if (m->mhp < 1)
                mon_killed(m);
        }
    }
    dmg = d(explosion_save == 0 ? 8 : 2, 8);
    redraw_flags |= 4;
    u_hp -= dmg;
    if (u_hp < 1)
        killer = "explosion";
}

/* EXE fb93c -- boulder room: a boulder flies diagonally from a random corner; timer re-armed. */
void room_boulder(int ri)   /* EXE fb93c */
{
    struct room *room = &rooms[ri];
    pos_t from = 0;
    int dirn = 0;

    if (u_room != room)
        return;
    switch (rn2(4)) {
    case 0: from = XY2POS(room->lx, room->ly); dirn = 24;  break;
    case 1: from = XY2POS(room->hx, room->ly); dirn = -22; break;
    case 2: from = XY2POS(room->lx, room->hy); dirn = 22;  break;
    case 3: from = XY2POS(room->hx, room->hy); dirn = -24; break;
    }
    if (u_swallowed == 0)
        launch_ray(rn2(5), from, dirn, 0x1e);
    start_timer(rn1(10, 10), TIMER_FN(room_boulder), ri, 0, 0);
}

/* EXE fba2e -- summoning room: a monster appears each time the timer fires. */
void room_summon(int ri)   /* EXE fba2e */
{
    struct room *room = &rooms[ri];

    if (u_room != room)
        return;
    pline("You hear a plink.");
    make_random_monster();
    start_timer(rn1(10, 5), TIMER_FN(room_summon), ri, 0, 0);
}

/* ------------------------------------------------------------------------------------------------
 * rhack -- EXE fba8a: read a command key (unless a counted/running command is in progress) and
 * dispatch.  cmd word = arg | key<<8:
 *   0x000f object-class index for getobj (needs 0x2000)   0x0070 run mode (arg >> 4)
 *   0x0080 prompt flag for getdir                          0x0700 fixed direction index
 *   0x0800 fixed direction   0x1000 ask direction   0x2000 ask object
 *   0x4000 keep repeat count   0x8000 command takes a turn
 * ------------------------------------------------------------------------------------------------ */
int rhack(void)   /* EXE fba8a */
{
    struct cmd *cmd;
    struct obj *obj = NULL;
    unsigned w;

    if (multi == 0 || (last_cmd != NULL && last_cmd->fn == CMD_FN(donumber))) {
        int key;
        run_mode = 0;
        moved_flag = 0;
        scr_x = u_oldx;                    /* EXE ef22: also updates the shadow cursor DS:48c2/48c4 */
        scr_y = u_oldy + 1;
        port_gotoxy(scr_x, scr_y);
        key = port_getkey();
        if (key >= 0x100) key &= 0xff;     /* GUESS: DOS getch returned 0 then the scan code */
        last_key = key;
        if (key < 0) key = 0x20;
        else if (key > 0x7f) key = 0x7f;
        cmd = &cmdtab[keymap[key]];
    } else {
        if (run_mode != 0) {
            domove();
            return 0;
        }
        cmd = last_cmd;
    }

    w = CMDWORD(cmd);
    if ((w & 0x2000) != 0) {
        obj = getobj(getobj_classes[w & 0xf], cmd->name);
        if (obj == NULL) {
            moving = 0;
            return 0;
        }
    }
    moving = (w & 0x8000) != 0;
    if ((w & 0x800) == 0) {
        if ((w & 0x1000) == 0) {
            u_dir = 0;
        } else if (getdir(w & 0x80) == 0) {
            moving = 0;
            return 0;
        }
    } else {
        u_dir = dirs[(w & 0x700) >> 8];
    }
    if ((w & 0x70) != 0) {
        run_mode = (int)((w & 0x70) >> 4);
        if (run_mode > 1)
            multi += 0x50;
    }
    if ((w & 0x4000) == 0)
        multi = 0;
    last_cmd = cmd;
    return ((cmdfn_t)cmd->fn)(obj);
}

/* ------------------------------------------------------------------------------------------------
 * Compatibility entry points under the generated placeholder names, so callers in other modules
 * (e.g. main_loop calling rhack) link to the real code until they are renamed.
 * ------------------------------------------------------------------------------------------------ */
