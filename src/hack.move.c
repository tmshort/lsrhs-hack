/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.move.c -- movement, traps, room effects, command dispatch (code 0xa665-0xbbda).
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
#include "hack.cmd.h"
#include "hack.obj.h"
#include "hack.misc.h"
#include "hack.lev.h"
#include "hack.mon.h"
#include "hack.mattk.h"
#include "hack.move.h"
#include "hack.inv.h"
#include "hack.pri.h"
#include "port.h"
#include <stdint.h>

/* ------------------------------------------------------------------------------------------------
 * File-local helpers
 * ------------------------------------------------------------------------------------------------ */
/* DS:26b2 -- the command executed last (rhack repeats it while multi != 0) */
static struct cmd *last_cmd;

/* DS:1bc4 -- triangular numbers 1,3,6,10,... used for trap damage dice counts */
static const int tri[10] = { 1, 3, 6, 10, 15, 21, 28, 36, 45, 55 };

/* DS:1bbc -- glyphs that do not stop a walk-run: light shade, box-drawing walls/corners */
static const unsigned char run_ok_glyphs[] = { G_FLOOR, G_VWALL, G_HWALL, G_TL, G_TR, G_BL, G_BR, 0 };

/* DS:1c58 -- run-around-corner table indexed by a 4-bit mask of passable neighbours:
 * 1 = cell -23 (west), 2 = +23 (east), 4 = +1 (south), 8 = -1 (north).  A single set bit gives the turn. */
static const int corner_dir[16] = { 0, DIR_W, DIR_E, 0, DIR_S, 0, 0, 0, DIR_N, 0, 0, 0, 0, 0, 0, 0 };

/* DS:2698 -- object classes accepted by getobj() for command argument 1..9 */
static const char *const getobj_classes[10] = {
    [GO_ANY] = 0, [GO_PUTON] = "-", [GO_TAKEOFF] = "+", [GO_WEAR] = "]", [GO_FOOD] = "%", [GO_POTION] = "!",
    [GO_SCROLL] = "?", [GO_WEAPON] = "(", [GO_WAND] = "/", [GO_CALL] = "=/?!"
};



/* index of room r in rooms[] (timer callbacks carry an int, not a pointer) */
static int room_index(const struct room *r) { return (int)(r - rooms); }

/* EXE f8cdb/f8aca pair: create a random monster, repeating while the new head monster is unplaced */
static void make_random_monster(void)
{
    do {
        makemon(0);
    } while (fmon->mpos != 0);
    mnexto(fmon);
}

/* Monsters with MF_HOOK_BUMP have a "bump" hook: the EXE did `(*(code*)DS[attk-2])(1)` with mtmp = monster.
 * The hook is mdat.hook. */
static void call_special_attack(struct monst *m)
{
    mattk_fn_t hook = m->mdat.hook;
    mtmp = m;
    if (hook != NULL)
        hook(1);
}

/* fight_target holds the fight target; make sure it still names a live monster. */
static struct monst *fight_target_mon(void)
{
    struct monst *m;
    for (m = fmon; m != NULL; m = m->nmon)
        if (m == fight_target)
            return m;
    return NULL;
}

/* "It moved!" -- the monster you were fighting is no longer at the target cell (shared by two paths) */
static void fight_target_gone(void)
{
    move_flag = 0;
    if (run_mode == RUN_KILL && u_confused == 0) {
        struct monst *target = fight_target_mon();
        if (target != NULL) {   /* GUESS: the EXE used the (possibly dangling) pointer unchecked */
            mtmp = target;
            u_dir = -mon_line_to_you(1);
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
 * Traps: what happens when you step on one (tail of domove).  trap->ttype low byte = type.
 * ------------------------------------------------------------------------------------------------ */
static void spring_trap(pos_t newpos, struct trap *trap)
{
    unsigned type;
    int i, n;

    nomul(0);
    type = trap->ttype & TRAP_TYPE_MASK;
    if ((trap->ttype & TRAP_SEEN) != 0 && rn2(6) == 0) {
        pline("You escape a%s.", trapname[type]);
        return;
    }
    trap->ttype |= TRAP_SEEN;
    if (u_invisible != 0)
        show_background(newpos);

    switch (type) {
    case TR_TRAPDOOR:
        pline("You fall through a trap door!");
        vision_off(u_pos, 1);
        clear_dirty_rect();
        do {
            savelev();
            dlevel++;
            getlev();
            u_hp -= rnd(8);
            levl[xupstair].scrsym = 0x3c;   /* '<' */
            if (xdnstair == 0) break;
        } while (rn2(4) == 0);
        redraw_flags |= REDRAW_HP;
        if (u_hp < 1) u_hp = 1;
        teleds_random();
        doredraw(NULL);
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
        /* mhitu_roll(level, damage, 1): the third argument is a count flag; the EXE passed a data-segment address (nonzero) */
        if (mhitu_roll(16, n, 1) == 0) {
            pline("You duck an arrow!");
        } else {
            pline("An arrow shot you!");
            if (u_hp < 1) killer = "arrow";
        }
        break;
    case TR_DART:
        n = d(dlevel / 5 + 1, 3);
        if (mhitu_roll(16, n, 1) == 0) {
            pline("A dart whizzes by you and vanishes!");
        } else {
            pline("You get hit by a dart!");
            if (rn2(6 - dlevel / 10) == 0) poisoned("dart");
            if (u_hp < 1) killer = "dart";
        }
        break;
    case TR_TELEP:
        tele();
        break;
    case TR_PIT:
        i = rn2(dlevel / 7 + 1);
        pline("You fall into a pit!");
        n = d(i + 1, 6);
        u_trap_is_pit = 1;
        u_trap_turns = i + 1 + n;
        n = d(tri[i], 6);
        redraw_flags |= REDRAW_HP;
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
            redraw_flags |= REDRAW_HP;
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
    for (idx = 0; idx < ROOM_NDOORS && room->doors[idx] != newpos; idx++)
        ;
    bit = 1u << (idx & 0x1f);

    if (((unsigned)room->locked & bit) != 0) {
        if (moved_flag != 0) nomul(0);
        if (rn2(0x1c - u_str) != 0) {
            pline("The door is locked.");
            return 0;
        }
        pline("The door WAS locked.");
        room->locked = (int)((unsigned)room->locked & ~bit);
    }

    if (u_room == NULL) {
        if (room->rtype != ROOM_ORDINARY) {
            switch (room->rtype) {
            case ROOM_SHOP:
                pline("Welcome to %s's %s.", shk_name, shk_type);
                u_inshop++;
                break;
            case ROOM_LOCK_ENTRY:
                if (to_type == CT_DOOR) {
                    pline("You hear a click.");
                    room->locked = (int)((unsigned)room->locked | bit);
                }
                break;
            case ROOM_COLORS:
                if (u_blind == 0 && (u_lamps != 0 || (cell_fl(newpos) & CF_LIT) != 0))
                    pline("This room is painted in strange colors.");
                break;
            case ROOM_BOMB:
                start_timer(rn1(20, 10), room_explode, room_index(room), 0, 0);
                FALLTHROUGH;
            case ROOM_SMELLY:
                pline("This room smells funny.");
                break;
            case ROOM_BOULDER:
                pline("There's something evil here...");
                start_timer(rn1(10, 10), room_boulder, room_index(room), 0, 0);
                break;
            case ROOM_SUMMON:
                start_timer(10, room_summon, room_index(room), 0, 0);
                break;
            case ROOM_HAPPY:
                pline("You feel unusually happy.");
                break;
            default:
                break;
            }
        }
        u_room = room;
    } else if (u_room->rtype == ROOM_LOCK_EXIT && to_type == CT_DOOR) {
        pline("You hear a click.");
        u_room->locked = (int)((unsigned)u_room->locked | bit);
    }
    return 1;
}

/* Moving off a door cell (old cell type 4/5) towards `to_type`.  Onto a corridor you leave the room (its leave messages); onto the floor
 * (or another door) you are entering it: a vanishing-door room loses its doors and a sliding-wall room locks them and arms its timer. */
static void leave_door(unsigned from_type, unsigned to_type, int entering_door)
{
    int i;
    int rtype;

    if (u_room == NULL)     /* GUESS: EXE dereferenced a null u_room here; cannot happen in play */
        return;
    rtype = u_room->rtype;

    if (to_type == CT_CORR) {
        if (rtype == ROOM_HAPPY) {
            pline("You feel rather sad now.");
        } else if (rtype == ROOM_COLORS) {
            pline("You feel strangely happy to be out of this room.");
        } else if (rtype == ROOM_SHOP) {
            u_inshop = 0;
            if (shop_bill != 0) {
                pline("You escaped without paying!");
                shop_markup = -1;
                shop_walk_out();
            }
        }
        u_room = NULL;
    } else if (rtype == ROOM_VANISH) {
        if (!entering_door) {
            /* doors of the room turn into wall; the loop in the EXE ran up to w[6] inclusive,
             * which only matters for a room with six doors (GUESS: stop at w[5]) */
            for (i = 0; i < ROOM_NDOORS && u_room->doors[i] != 0; i++) {
                pos_t dp = u_room->doors[i];
                unsigned fl = levl[dp].fl;
                if ((fl & CF_TYPE) == CT_DOOR) {
                    levl[dp].fl = (unsigned char)((fl & BITS_NOT(CF_TYPE)) | CT_SDOOR);
                    if ((fl & CF_SEEN) == 0)
                        levl[dp].scrsym = (unsigned char)back_to_glyph(dp);
                    else
                        show_background(dp);
                }
            }
        }
    } else if (rtype == ROOM_WALLS) {
        if (from_type == CT_DOOR)
            u_room->locked = 0xffff;
        start_timer(10, room_slide_walls, room_index(u_room), 0, 0);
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

    if (u_blind != 0 || (u_lamps == 0 && (cell_fl(newpos) & CF_LIT) == 0))
        return;

    /* perpendicular step and "diagonal" flag for the current direction */
    adir = u_dir < 0 ? -u_dir : u_dir;
    for (k = 0; k < 4; k++)
        if (side[k].dir == adir) { perp = side[k].perp; diag = side[k].diag; break; }

    if (run_mode == RUN_WALK) {
        if ((cell_fl(newpos + u_dir) & CF_OBJ) == 0 && (cell_fl(newpos + perp) & CF_OBJ) == 0 &&
            (cell_fl(newpos - perp) & CF_OBJ) == 0) {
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
        unsigned t1 = (unsigned)cell_typ(newpos - perp);
        unsigned t2 = (unsigned)cell_typ(newpos + perp);
        if (opt_passgo != 0 && to_type == CT_CORR && cell_typ(newpos + u_dir) > CT_SDOOR && (t1 > CT_SDOOR || t2 > CT_SDOOR))
            nomul(0);
        if (to_type == CT_ROOM && (t1 == CT_DOOR || t1 == CT_NODOOR || t2 == CT_DOOR || t2 == CT_NODOOR))
            nomul(0);
    }
}

/* ------------------------------------------------------------------------------------------------
 * domove -- EXE fa665.  Called for every movement command (cmdtab arg 0x10..0x50), also for each
 * repeat step of a run (via rhack).
 * ------------------------------------------------------------------------------------------------ */
int domove(struct obj *unused_obj UNUSED)   /* EXE fa665 */
{
    pos_t oldpos, newpos;
    struct monst *mtarget;
    struct trap *trap;
    struct gold *g;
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
    mtarget = mon_at(newpos);
    if (mtarget != NULL) {
        if (run_mode < RUN_FIGHT) {
            if (u_berserk == 0 || moved_flag != 0) {
                multi = 0;
            } else {
                run_mode = RUN_KILL;
                multi = MULTI_RUN;
                fight_target = mtarget;
            }
        } else if (mtarget != fight_target) {
            fight_target_gone();
            return 0;
        }
        if (moved_flag != 0) {
            show_you();
            if (cell_ch(mtarget->mpos) == mtarget->mdat.mlet) {
                move_flag = 0;
                return 0;
            }
        }
        if ((mtarget->mdat.mflags & MF_HOOK_BUMP) != 0) {
            mtmp = mtarget;
            call_special_attack(mtarget);
            return 0;
        }
        if (attmon_to_hit(mtarget, uwep, 0) != 0)
            attack(mtarget, uwep);
        return 0;
    }

    /* fighting a monster that has since moved away */
    if (run_mode >= RUN_FIGHT) {
        fight_target_gone();
        return 0;
    }

    /* running stops in front of a known trap */
    trap = trap_at(newpos);
    if (trap != NULL && (trap->ttype & TRAP_SEEN) != 0 && moved_flag != 0) {
        run_mode = RUN_NONE;
        multi = 0;
        show_you();
        if (u_confused == 0) move_flag = 0;
        return 0;
    }

    from_type = (unsigned)cell_typ(oldpos);
    to_type = (unsigned)cell_typ(newpos);

    /* target is solid: possibly follow a corridor bend ('passgo'), else stop */
    if (to_type < CT_DOOR) {
        if (opt_passgo != 0 && from_type == CT_CORR && multi != 0 && moved_flag != 0) {
            unsigned mask = 0;
            if (u_dir != DIR_E && cell_typ(oldpos + DIR_W) > CT_SDOOR) mask |= 1;
            if (u_dir != DIR_W && cell_typ(oldpos + DIR_E) > CT_SDOOR) mask |= 2;
            if (u_dir != DIR_N && cell_typ(oldpos + DIR_S) > CT_SDOOR) mask |= 4;
            if (u_dir != DIR_S && cell_typ(oldpos + DIR_N) > CT_SDOOR) mask |= 8;
            u_dir = corner_dir[mask];
            if (u_dir != 0) {
                move_flag = 0;
                if (multi < MULTI_RUN) multi++;
                return 0;
            }
        }
        run_mode = RUN_NONE;
        multi = 0;
        if (moved_flag != 0) show_you();
        if (u_confused == 0) move_flag = 0;
        return 0;
    }

    entering_door = (to_type == CT_DOOR || to_type == CT_NODOOR);
    leaving_door = (from_type == CT_DOOR || from_type == CT_NODOOR);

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

    if (run_mode > RUN_MOVE)
        run_stop_checks(newpos, to_type, entering_door);

    /* redraw: where you were and where you are */
    if (cell_ch(oldpos) == 1)
        show_background(oldpos);

    if (u_blind == 0) {
        if (u_lamps != 0) {
            prl1(newpos + u_dir, u_dir, newsym);
            prl1(oldpos - u_dir, -u_dir, maybe_unsee);
        }
        if ((cell_fl(oldpos) & CF_LIT) == 0) {
            if ((cell_fl(newpos) & CF_LIT) == 0) {
                if (u_lamps != 0 && entering_door) {
                    newsym(newpos + DIR_W);
                    newsym(newpos + DIR_E);
                    newsym(newpos + DIR_N);
                    newsym(newpos + DIR_S);
                }
            } else {
                vision_on();
            }
        } else if ((cell_fl(newpos) & CF_LIT) == 0) {
            vision_off(oldpos, 1);
            if (u_lamps != 0) {
                prl1(newpos - u_dir, -u_dir, newsym);
                prl1(newpos + u_dir, u_dir, newsym);
            }
        }
    }
    if (u_blind != 0 || (u_lamps == 0 && (cell_fl(oldpos) & CF_LIT) == 0)) {
        unsigned fl = levl[oldpos].fl;
        levl[oldpos].fl = (unsigned char)(fl & BITS_NOT(CF_CANSEE));
        if ((fl & CF_SEEN) == 0)
            mark_cell_dirty(oldpos);
    }
    if (multi < 2)
        show_you();

    /* gold on the floor */
    g = gold_at(newpos);
    if (g != NULL) {
        unsigned amt = g->amount;
        pline("%u gold pieces.", amt);
        score_add((long)amt);
        u_gold = (u_gold + amt) & 0xffff;
        redraw_flags |= REDRAW_GOLD;
        list_unlink_free(&fgold, g);
        nomul(0);
        if (u_invisible != 0)
            show_background(newpos);
    }
    /* objects on the floor */
    if (obj_at(newpos) != NULL) {
        nomul(0);
        if (opt_take != 0)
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
void room_slide_walls(intptr_t arg)   /* EXE fb492 */
{
    int ri = (int)arg;
    struct room *room = &rooms[ri];
    pos_t a, b, c, dd;          /* interior corners: (lx+1,ly+1) (lx+1,hy-1) (hx-1,ly+1) (hx-1,hy-1) */
    pos_t start, stop, far_end;
    int step, adv;
    unsigned char wallch;
    pos_t door0 = room->doors[0];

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

    if (cell_typ(door0 + DIR_S) == CT_ROOM) {            /* door in the top wall: bottom wall rises */
        step = DIR_E; adv = DIR_N; wallch = G_HWALL;
        start = b; stop = a; far_end = dd;
    } else if (cell_typ(door0 + DIR_N) == CT_ROOM) {     /* door in the bottom wall: top wall descends */
        step = DIR_E; adv = DIR_S; wallch = G_HWALL;
        start = a; stop = b; far_end = c;
    } else if (cell_typ(door0 + DIR_E) == CT_ROOM) {    /* door in the left wall: right wall moves left */
        step = DIR_S; adv = DIR_W; wallch = G_VWALL;
        start = c; stop = a; far_end = dd;
    } else {                                /* door in the right wall: left wall moves right */
        step = DIR_S; adv = DIR_E; wallch = G_VWALL;
        start = a; stop = c; far_end = b;
    }

    /* skip over wall segments that already moved */
    for (; cell_typ(start) == CT_WALL && start != stop; start += adv)
        far_end += adv;
    if (start != stop)
        start_timer(10, room_slide_walls, ri, 0, 0);

    for (; start != far_end + step; start += step) {
        unsigned fl = levl[start].fl;
        struct gold *g;
        struct trap *tr;
        struct obj *o;
        struct monst *m;

        levl[start].fl = (unsigned char)((fl & BITS_NOT(CF_TYPE)) | CT_WALL);
        if ((fl & CF_CANSEE) == 0)
            levl[start].fl |= CF_OBJ;
        else
            set_glyph(start, wallch);

        /* objects are pushed ahead of the wall; those crushed against the far wall vanish */
        o = obj_at(start);
        if (o != NULL) {
            pos_t np = o->opos + adv;
            unsigned char glyph = (unsigned char)o->olet;
            o->opos = np;
            if (cell_typ(np) != CT_ROOM)
                list_unlink_free(&fobj, o);   /* GUESS: display below uses the saved values */
            if ((cell_fl(np) & CF_CANSEE) == 0)
                levl[np].fl |= CF_OBJ;
            else
                set_glyph(np, glyph);
        }
        m = mon_at(start);
        if (m != NULL) {
            m->mpos += adv;
            if (cell_typ(m->mpos) == CT_ROOM)
                mon_display(m);
            else
                rloc(m);
        }
        g = gold_at(start);
        if (g != NULL)
            list_unlink_free(&fgold, g);
        tr = trap_at(start);
        if (tr != NULL)
            list_unlink_free(&ftrap, tr);

        if (u_pos == start) {
            unsigned fl2;
            m = mon_at(start + adv);
            if (m != NULL)
                rloc(m);
            if ((cell_fl(u_pos) & CF_LIT) == 0)
                prl1(u_pos - adv, -adv, maybe_unsee);
            u_pos += adv;
            fl2 = cell_fl(u_pos);
            if ((fl2 & CF_LIT) == 0 || (fl2 & CF_TYPE) == CT_NODOOR)
                prl1(u_pos + adv, adv, newsym);
            if ((cell_fl(u_pos) & CF_TYPE) < CT_NODOOR) {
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
void room_explode(intptr_t arg)   /* EXE fb839 */
{
    int ri = (int)arg;
    struct room *room = &rooms[ri];
    struct obj *o;
    struct monst *m, *next;
    int count = 0, dmg;

    if (u_room != room)
        return;
    for (o = invent; o != NULL; o = o->nobj)
        if (o->olet == '"' && (o->ofl & OF_LIT) != 0)
            count++;
    if (count == 0)
        return;

    pline("You are engulfed in a huge explosion.");
    for (m = fmon; m != NULL; m = next) {
        next = m->nmon;
        if (roomat(m->mpos) == room) {
            if ((m->mdat.mflags & MF_FIRE_HEAVY) != 0)
                m->mhp -= d(8, 8);
            if ((m->mdat.mflags & MF_FIRE_LIGHT) != 0)
                m->mhp -= d(4, 8);
            if (m->mhp < 1)
                delmon(m);
        }
    }
    dmg = d(u_fire_cold_res == 0 ? 8 : 2, 8);
    redraw_flags |= REDRAW_HP;
    u_hp -= dmg;
    if (u_hp < 1)
        killer = "explosion";
}

/* EXE fb93c -- boulder room: a boulder flies diagonally from a random corner; timer re-armed. */
void room_boulder(intptr_t arg)   /* EXE fb93c */
{
    int ri = (int)arg;
    struct room *room = &rooms[ri];
    pos_t from = 0;
    int dirn = 0;

    if (u_room != room)
        return;
    switch (rn2(4)) {
    case 0: from = XY2POS(room->lx, room->ly); dirn = DIR_SE; break;
    case 1: from = XY2POS(room->hx, room->ly); dirn = DIR_SW; break;
    case 2: from = XY2POS(room->lx, room->hy); dirn = DIR_NE; break;
    case 3: from = XY2POS(room->hx, room->hy); dirn = DIR_NW; break;
    default:
        break;
    }
    if (u_swallowed == 0)
        buzz(rn2(5), from, dirn, 0x1e);
    start_timer(rn1(10, 10), room_boulder, ri, 0, 0);
}

/* EXE fba2e -- summoning room: a monster appears each time the timer fires. */
void room_summon(intptr_t arg)   /* EXE fba2e */
{
    int ri = (int)arg;
    struct room *room = &rooms[ri];

    if (u_room != room)
        return;
    pline("You hear a plink.");
    make_random_monster();
    start_timer(rn1(10, 5), room_summon, ri, 0, 0);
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

    if (multi == 0 || (last_cmd != NULL && last_cmd->fn == donumber)) {
        int key;
        run_mode = RUN_NONE;
        moved_flag = 0;
        scr_x = u_oldx;                    /* EXE ef22: also updates the shadow cursor DS:48c2/48c4 */
        scr_y = u_oldy + 1;
        port_gotoxy(scr_x, scr_y);
        key = port_getkey();
        if (key >= 0x100) key &= 0xff;     /* GUESS: DOS getch returned 0 then the scan code */
        last_key = key;
        if (key < 0) key = ' ';
        else if (key >= KEYMAP_SIZE) key = KEYMAP_SIZE - 1;
        cmd = &cmdtab[keymap[key]];
    } else {
        if (run_mode != RUN_NONE) {
            domove(NULL);
            return 0;
        }
        cmd = last_cmd;
        if (cmd == NULL)                             /* nothing to repeat */
            return 0;
    }

    w = cmd->flags;
    if ((w & CW_ASKOBJ) != 0) {
        obj = getobj(getobj_classes[w & CW_CLASS_MASK], cmd->name);
        if (obj == NULL) {
            move_flag = 0;
            return 0;
        }
    }
    move_flag = (w & CW_TURN) != 0;
    if ((w & CW_FIXDIR) == 0) {
        if ((w & CW_ASKDIR) == 0) {
            u_dir = 0;
        } else if (getdir(w & CW_DIRPROMPT) == 0) {
            move_flag = 0;
            return 0;
        }
    } else {
        u_dir = dirs[(w & CW_FIXDIR_MASK) >> CW_FIXDIR_SHIFT];
    }
    if ((w & CW_RUN_MASK) != 0) {
        run_mode = (int)((w & CW_RUN_MASK) >> CW_RUN_SHIFT);
        if (run_mode > RUN_MOVE)
            multi += MULTI_RUN;
    }
    if ((w & CW_KEEPCOUNT) == 0)
        multi = 0;
    last_cmd = cmd;
    return cmd->fn(obj);
}

