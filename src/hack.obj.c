/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.obj.c -- object use + fighting (EXE 0x2aa8-0x41da).
 *
 * Ring removal effects, thrown/zapped missiles and rays, calling object types,
 * food/hunger adjustment, picking things up, the to-hit and damage rolls for
 * hand-to-hand and thrown weapons, killing a monster, and the throw command.
 *
 * Every function is annotated with its EXE address.  The DS offsets of the
 * globals used here are given in the macro block below.
 */
#include "hack.h"
#include "port.h"
#include "hack.cmd.h"
#include "hack.obj.h"
#include "hack.misc.h"
#include "hack.lev.h"
#include "hack.mon.h"
#include "hack.inv.h"
#include "hack.pri.h"

/* ---- tables from the data segment ---------------------------------------------- */
/* DS:0ac8: names of the six ray types (zap type 0..5) */
static const char *const ray_name[6] = {
    "magic missile", "bolt of fire", "sleep ray", "bolt of cold", "death ray", "lightning bolt"
};
/* DS:3108: weapon names, indexed by otyp of a ')' object */
static const char *const weapon_name[14] = {
    "arrow", "sling bullet", "crossbow bolt", "dart", "mace", "axe", "flail", "long sword",
    "two handed sword", "dagger", "spear", "bow", "sling", "crossbow"
};
/* DS:0c90 / DS:0cac: damage die of a weapon against small / large monsters */
static const int weapon_dmg_small[14] = { 6, 4, 4, 3, 6, 6, 6, 8, 10, 4, 6, 4, 6, 4 };
static const int weapon_dmg_large[14] = { 6, 6, 6, 2, 6, 4, 4, 12, 6, 3, 8, 6, 6, 6 };
/* DS:0c6e: monster to-hit base by monster level (0..16) */
static const int mon_tohit_base[17] = { 9, 10, 13, 14, 15, 16, 17, 17, 18, 19, 20, 20, 21, 21, 22, 22, 23 };
static void obj_set_count(struct obj *o, int n)
{
    o->ofl = (unsigned short)((o->ofl & OF_CLR(OF_QUANMASK)) | n);
}

/* put obj in a monster's pack (struct monst.minvent, EXE +0x1e) */
static void mon_give_obj(struct monst *m, struct obj *obj)
{
    struct obj *head = (m)->minvent;

    addobj(obj, &head, 0);
    (m)->minvent = head;
}

/* The effect slot of ring type otyp (0..13): the int holding its timer slot or -1 while worn, in the order of
 * the EXE's ring table (the slots are consecutive words from DS:48a6).  NULL for ring types without a slot. */
int *ring_slot(int otyp)
{
    switch (otyp) {
    case RG_TELEPORTATION:  return &u_teleportitis;
    case RG_AGGRAVATE_MONSTER:  return &u_aggravate;
    case RG_HUNGER:  return &u_hunger_ring;
    case RG_MONSTER_CREATION:  return &u_monster_creation;
    case RG_BERSERKING:  return &u_berserk;
    case RG_REGENERATION:  return &u_regeneration;
    case RG_SEARCHING:  return &u_searching;
    case RG_SEE_INVISIBLE:  return &u_see_invisible;
    case RG_STEALTH:  return &u_stealth;
    case RG_ANOTHER_CHANCE:  return &u_another_chance;
    case RG_POISON_RESISTANCE: return &u_poison_res;
    case RG_FIRE_AND_COLD_RESISTANCE: return &u_fire_cold_res;
    case RG_PROTECTION_FROM_MAGIC: return &u_magic_prot;
    case RG_ADORNMENT: return &u_adornment;
    default: return NULL;
    }
}

/* EXE f2aa8: side effects of taking a ring off.  Rings 0..13 are plain flags; rings
 * 14.. are the "+N" rings whose enchantment was added to a statistic when worn. */
void ringoff_effects(struct obj *ring)
{
    int otyp = ring->otyp;
    int spe;

    if (otyp <= RG_ADORNMENT) {
        /* a second ring of the same kind keeps the flag alive */
        if (uleft != NULL && otyp == uleft->otyp)
            return;
        if (uright == NULL || otyp != uright->otyp)
            *ring_slot(otyp) = 0;
        return;
    }
    spe = obj_spe(ring);
    switch (otyp) {
    case RG_GAIN_STRENGTH:
        u_str -= spe;
        u_strmax -= spe;
        setup_you();
        break;
    case RG_INCREASE_DAMAGE:
        u_dmgbonus -= spe;
        break;
    case RG_PROTECTION:
        u_ac -= spe;
        redraw_flags |= REDRAW_AC;
        break;
    case RG_INCREASE_HIT_POINTS: {
        int newhp = u_hp - spe;
        u_hpmax -= spe;
        u_hp = newhp;
        if (newhp < 1)
            killer = "ring";
        redraw_flags |= REDRAW_HP | REDRAW_HPMAX;
        break;
    }
    default:
        break;
    }
}

/* EXE f2b8b: trace a missile `range` cells from the player along `delta` (a cell-index
 * step).  Returns the first monster hit (0 if none) and the final cell in *endpos.
 * (Original Hack's bhit().)  While swallowed the engulfer is always the target. */
struct monst *bhit(int delta, int range, pos_t *endpos)
{
    pos_t pos = u_pos;
    struct monst *mp;

    if (u_swallowed != 0) {
        *endpos = pos;
        return u_stuck;
    }
    for (;;) {
        if (range == 0) {
            *endpos = pos;
            return NULL;
        }
        pos += delta;
        mp = find_by_pos(pos, fmon);
        if (mp != NULL)
            break;
        range--;
        if (cell_typ(pos) < CELL_OPEN_MIN) {      /* ran into a wall: stop on the last free cell */
            *endpos = pos - delta;
            return NULL;
        }
    }
    *endpos = pos;
    return mp;
}

/* EXE f2ff5: a ray of type `type` (0 magic missile, 1 fire, 2 sleep, 3 cold, 4 death,
 * 5 lightning) hits monster `mp` */
static void zhitm(struct monst *mp, int type)
{
    unsigned flags;

    hit_msg(ray_name[type], mp);
    flags = MON_FLAGS(mp);
    switch (type) {
    case 0:
        mp->mhp -= d(2, 6);
        break;
    case 1:
        if (flags & MF_FIRE_HEAVY)
            mp->mhp -= d(6, 6);
        if (flags & MF_FIRE_LIGHT)
            mp->mhp -= d(3, 6);
        break;
    case 2:
        if (!(flags & MF_UNDEAD))
            mp->mmode = (unsigned char)((mp->mmode & ~MMODE_MSTAT_MASK) | MSTAT_FROZ);
        break;
    case 3:
        if (flags & MF_COLD_HEAVY)
            mp->mhp -= d(6, 6);
        if (flags & MF_COLD_LIGHT)
            mp->mhp -= d(3, 6);
        break;
    case 4:
        if (!(flags & MF_UNDEAD))
            mp->mhp = -1;
        break;
    case 5:
        if (MON_LETTER(mp) != 'E')
            mp->mhp -= d(6, 6);
        break;
    default:
        break;
    }
    if (mp->mhp < 1)
        killed(mp);
}

/* EXE f2c11: fire a ray (original Hack's buzz()).  `pos` is the starting cell, `delta`
 * the step per move (+-1, +-23 straight, +-22/+-24 diagonal), `range` the number of
 * steps; hitting something costs 3 instead of 1.  Rays bounce off walls.  The drawn
 * trail is erased afterwards. */
void buzz(int type, pos_t pos, int delta, int range)
{
    struct { int x, y, ch; } trail[64];
    int ntrail = 0;
    int sym = 0, alt = 0, i, adelta;
    struct monst *mp;

    if (u_swallowed != 0) {
        zhitm(u_stuck, type);
        return;
    }
    adelta = delta < 0 ? -delta : delta;
    switch (adelta) {
    case 1:  sym = G_VWALL;  break;
    case 23: sym = G_HWALL; break;
    case 24: sym = '\\';      break;
    case 22: sym = '/';       break;
    default:
        break;
    }

    for (;;) {
        for (;;) {
            if (range-- < 1) {                 /* done: erase the trail */
                for (i = 0; i < ntrail; i++)
                    put_map_char(trail[i].x, trail[i].y, trail[i].ch);
                return;
            }
            pos += delta;
            mp = find_by_pos(pos, fmon);
            if (mp == NULL) {
                if (pos == u_pos) {
                    if (rn2(20) < 21 - u_ac) {
                        range -= 2;
                        pline("The %s hits you!", ray_name[type]);
                        switch (type) {
                        case 0:
                            if (u_magic_prot == 0) {
                                u_hp -= d(2, 6);
                                redraw_flags |= REDRAW_HP;
                            }
                            break;
                        case 1:
                            if (u_fire_cold_res == 0) {
                                u_hp -= d(6, 6);
                            } else {
                                pline("You don't feel hot!");
                                u_hp -= rnd(6);
                            }
                            redraw_flags |= REDRAW_HP;
                            break;
                        case 2:
                            if (u_magic_prot == 0)
                                nomul(-rnd(25));      /* nomul(): fall asleep */
                            break;
                        case 3:
                            if (u_fire_cold_res == 0) {
                                u_hp -= d(6, 6);
                            } else {
                                u_hp -= rnd(6);
                                pline("You don't feel cold!");
                            }
                            redraw_flags |= REDRAW_HP;
                            break;
                        case 4:
                            if (u_magic_prot == 0 || rn2(2) != 0)
                                u_hp = -1;
                            break;
                        case 5:
                            u_hp -= d(6, 6);
                            redraw_flags |= REDRAW_HP;
                            break;
                        default:
                            break;
                        }
                        if (u_hp < 1)
                            killer = ray_name[type];
                    } else {
                        pline("The %s whizzes by you!", ray_name[type]);
                    }
                }
            } else if (rn2(20) < 24 - MON_DEFENSE(mp)) {
                zhitm(mp, type);
                range -= 2;
            } else {
                miss_msg(ray_name[type], mp);
            }
            pos2xy(pos);
            put_map_char(cx, cy, sym);
            if (ntrail < 64) {
                trail[ntrail].x = cx;
                trail[ntrail].y = cy;
                trail[ntrail].ch = (cell_fl(pos) & CF_SEEN) ? levl[pos].scrsym : ' ';
                ntrail++;
            }
            if (cell_typ(pos) >= CELL_OPEN_MIN)
                continue;                      /* still in open space */
            break;
        }
        /* hit a wall: bounce */
        if (cell_fl(pos) & CF_CANSEE)
            pline("The %s bounces!", ray_name[type]);
        adelta = delta < 0 ? -delta : delta;
        switch (adelta) {
        case 1:  alt = 23; break;
        case 22: alt = 24; break;
        case 23: alt = 23; break;
        case 24: alt = 22; break;
        default:
            break;
        }
        {
            int prev = cell_typ(pos - delta);
            if (prev == cell_typ(pos + alt))
                delta = alt;
            else if (prev == cell_typ(pos - alt))
                delta = -alt;
            else
                delta = -delta;
        }
        adelta = delta < 0 ? -delta : delta;
        if (adelta == DIR_SE)
            sym = '\\';
        else if (adelta == DIR_NE)
            sym = '/';
        range--;
    }
}

/* EXE f3127: an unidentified potion or scroll had no visible effect.  Offers to name
 * the type, then uses the object up (a scroll only sometimes vanishes). */
void strange_feeling(struct obj *obj)
{
    int otyp;
    unsigned r;

    pline("You have a strange feeling, but it passes.");
    otyp = obj->otyp;
    if (obj->olet == '?') {
        if ((objknown[otyp] & ID_SCROLL) == 0 && called_scroll[otyp] == NULL)
            docall(obj);
        r = (unsigned)rn2(100);
        if (((unsigned)scroll_prob[obj->otyp] * (unsigned)u_lev >> 1) < r) {
            pline("The scroll vanishes!");
            useup(obj);
        }
    } else {
        if ((objknown[otyp] & ID_POTION) == 0 && called_potion[otyp] == NULL)
            docall(obj);
        useup(obj);
    }
}

/* EXE f31dd: eating: add `nutrition` turns to the hunger clock (timers[0]) and move the
 * hunger state (0 fine, 1 hungry, 2 weak, 3 fainting) accordingly.  Eating more than
 * 0xabe turns beyond now makes you vomit and resets the clock to moves+500. */
void add_nutrition(int nutrition)
{
    unsigned slow = (u_hunger_ring == 0 && u_regeneration == 0) ? 0 : 1;
    int newclock = (int)TIMER_HUNGER.when + nutrition;
    int lim;

    switch (u_hunger_state) {
    case HS_HUNGRY:
        pline("You feel ok now.");
        u_hunger_state = HS_OK;
        redraw_flags |= REDRAW_HUNGER;
        break;
    case HS_WEAK:
        /* the original computes (condition ? 0x4b : 0x96) and then tests it against 0:
         * always non-zero, so only the "still hungry" branch is ever taken */
        lim = ((unsigned)(newclock - (int)moves) < slow) ? 0x4b : 0x96;
        if (lim == 0) {
            pline("You feel fine now.");
            u_hunger_state = HS_OK;
        } else {
            pline("You still feel hungry.");
            u_hunger_state = HS_HUNGRY;
        }
        losestr(-1);
        redraw_flags |= REDRAW_HUNGER;
        break;
    case HS_FAINTING:
        if (nutrition < (slow == 0 ? 0x32 : 0x19)) {
            pline("You feel weak now.");
            u_hunger_state = HS_WEAK;
        } else if (nutrition < (slow == 0 ? 0x96 : 0x4b)) {
            pline("You only feel hungry now.");
            u_hunger_state = HS_HUNGRY;
            losestr(-1);
        } else {
            u_hunger_state = HS_OK;
            losestr(-1);
            pline("You feel alert now.");
        }
        redraw_flags |= REDRAW_HUNGER;
        newclock = (int)moves + nutrition;
        break;
    default:
        break;
    }
    if ((unsigned)(newclock - (int)moves) < 0xabf) {
        TIMER_HUNGER.when = (unsigned)newclock;
    } else {
        pline("You overate!  You vomit.");
        TIMER_HUNGER.when = moves + 500;
    }
}

/* EXE f332d: uncurse an object and raise its enchantment by one (up to +4) */
void obj_uncurse_plus(struct obj *obj)
{
    int spe;

    spe = obj_spe(obj);
    obj->ofl &= OF_CLR(OF_CURSED);
    spe += 1;
    if (spe < 5)
        set_spe(obj, spe);
}

/* EXE f336c: lower an object's enchantment by one */
void obj_enchant_minus(struct obj *obj)
{
    set_spe(obj, obj_spe(obj) - 1);
}

/* EXE f3396: the 'call' command: ask for a name and store it for the object's type
 * (only !, ?, / and = objects have name tables). */
int docall(struct obj *obj)
{
    char *name;
    char **slot;

    pline("Call it:");
    getlin();                                    /* getlin() into linebuf */
    if (linebuf[0] == '\0') {
        name = NULL;
    } else {
        name = alloc((unsigned)strlen(linebuf) + 1);
        strcpy(name, linebuf);
    }
    switch (obj->olet) {
    case '=': slot = &called_ring[obj->otyp];   break;
    case '/': slot = &called_wand[obj->otyp];   break;
    case '!': slot = &called_potion[obj->otyp]; break;
    case '?': slot = &called_scroll[obj->otyp]; break;
    default:
        /* GUESS: the EXE leaves the slot pointer uninitialised for other classes
         * (callers only pass !?/=); drop the name instead of crashing */
        free(name);
        return 0;
    }
    if (*slot != NULL)
        free(*slot);
    *slot = name;
    return 0;
}

/* EXE f3465: may the player get rid of `obj` (drop/throw)?  Returns 1 and prints a
 * message if it is worn or a cursed wielded/armour item; otherwise unwields it. */
int cantdrop(struct obj *obj)
{
    if (uarm == obj || obj == uright || obj == uleft) {
        pline("You are wearing that!");
        return 1;
    }
    if (obj == uwep) {
        if (obj->ofl & OF_CURSED) {
            pline("It's cursed!  You can't.");
            return 1;
        }
        uwep = NULL;
    }
    if (obj == uarms) {
        if (obj->ofl & OF_CURSED) {
            pline("It's cursed!  You can't.");
            return 1;
        }
        u_ac -= obj_spe(obj) + 2;
        uarms = NULL;
        redraw_flags |= REDRAW_AC;
    }
    if (obj->ofl & OF_LIT)
        unlight(obj);                               /* put out the light, cancel its timer */
    return 0;
}

/* EXE f3515: pick up the objects lying at the player's position, splitting stacks
 * that are too heavy, merging into the (class-sorted) inventory. */
void pickup(void)
{
    struct obj *prev = NULL;                 /* inventory node before `p` while scanning */
    struct obj *scan = fobj;        /* continue scanning the floor list from here */
    struct obj *obj, *cur, *p;
    int wt, count, n, c;

    for (;;) {
        obj = find_by_pos(u_pos, scan);
        if (obj == NULL)
            return;
        scan = obj->nobj;
        wt = obj_weight(obj);                   /* weight of the whole stack */

        if ((unsigned)u_wtmax < (unsigned)(u_wtcur + wt)) {
            /* too heavy: can we take a part of the stack? */
            count = OBJ_LOW6(obj);
            n = 0;
            if (obj->olet != '[' && count != 1 && (unsigned)u_wtmax > (unsigned)u_wtcur) {
                int per = count != 0 ? wt / count : 0;
                n = per != 0 ? (int)(((unsigned)u_wtmax - (unsigned)u_wtcur) / (unsigned)per) : 0;
            }
            if (n < 1) {
                strcpy(linebuf, "You can't lift ");
                objnam(obj, linebuf + 15);
                pline("%s", linebuf);
                continue;
            }
            if (opt_takeask != 0) {
                snprintf(linebuf, sizeof linebuf, "Take %d of ", n);
                objnam(obj, linebuf + strlen(linebuf));
                strcat(linebuf, "  ?");
                pline("%s", linebuf);
                c = ask_key("NnYy");
                if (c == 'n' || c == 'N')
                    continue;
                if (c == KEY_ESC)
                    return;
            }
            /* split n items off into a new object that goes right after the original */
            cur = alloc(sizeof(struct obj));
            memcpy(cur, obj, sizeof(struct obj));
            obj_set_count(cur, n);
            obj_add_count(obj, -n);                /* reduce the original's count */
            cur->nobj = obj->nobj;
            obj->nobj = cur;
            wt = (wt / count) * n;
        } else {
            cur = obj;
            if (opt_takeask != 0) {
                strcpy(linebuf, "Take ");
                objnam(obj, linebuf + 5);
                strcat(linebuf, "  ?");
                pline("%s", linebuf);
                c = ask_key("NnYy");
                if (c == 'n' || c == 'N')
                    continue;
                if (c == KEY_ESC)
                    return;
            }
        }

        /* take `cur` */
        u_wtcur += wt;
        unlink_node(cur, &fobj);
        if (u_inshop != 0)
            addtobill(cur);                    /* addtobill */
        if (invent == NULL || (unsigned char)cur->olet < (unsigned char)invent->olet) {
            cur->nobj = invent;
            invent = cur;
        } else {
            p = invent;
            for (;;) {
                if (!(cur->ofl & OF_UNPAID) && merged(p, cur) != 0) {
                    obj_add_count(p, OBJ_LOW6(cur));
                    free(cur);
                    cur = p;
                    break;
                }
                if ((unsigned char)cur->olet < (unsigned char)p->olet) {
                    prev->nobj = cur;
                    cur->nobj = p;
                    break;
                }
                if (p->nobj == NULL) {
                    p->nobj = cur;
                    cur->nobj = NULL;
                    break;
                }
                prev = p;
                p = p->nobj;
            }
        }
        prinv(cur);                          /* show the inventory line for the picked-up object */
        if (u_invisible != 0)
            show_background(u_pos);                  /* redraw the cell */
    }
}

/* EXE f37d8: does a thrown/zapped/wielded `weapon` (may be NULL) hit monster `mp`?
 * `tmp` is the caller's bonus.  Wakes sleeping monsters, makes peacefuls angry and
 * prints the miss message (when not running).  Returns 1 on a hit. */
int attmon_to_hit(struct monst *mp, struct obj *weapon, int tmp)
{
    int state;

    tmp += (u_tohit + 10) - (MON_DEFENSE(mp) + u_swallowed);
    if (weapon != NULL) {
        if (weapon->olet == '/' && weapon->otyp == WA_WONDER && obj_spe(weapon) != 0) {
            tmp += 3;
        } else if (weapon->olet == ')') {
            tmp += obj_spe(weapon);
            if (weapon->otyp == WP_TWO_HANDED_SWORD)
                tmp -= 1;
            else if (weapon->otyp == WP_DAGGER)
                tmp += 2;
        }
    }
    state = mp->mmode & MMODE_MSTAT_MASK;
    if (state == MSTAT_FROZ) {
        tmp += 4;
        if (rn2(26) == 0)
            mp->mmode &= ~MMODE_MSTAT_MASK;
    } else if (state == MSTAT_SLEEP) {
        mp->mmode &= ~MMODE_MSTAT_MASK;
        tmp += 2;
    } else if (state == MSTAT_FLEE) {
        tmp += 2;
    }
    if ((mp->mmode & MMODE_PEACE_MASK) >> MMODE_PEACE_SHIFT != 0) {
        monnam("%s%s gets angry.", mp);
        mp->mmode &= ~MMODE_PEACE_MASK;
    }
    if (rnd(20) <= tmp)
        return 1;
    if (run_mode < RUN_FIGHT) {
        if (weapon == NULL || weapon == uwep || weapon->olet != ')')
            monnam("You miss %s%s", mp);
        else
            miss_msg(weapon_name[weapon->otyp], mp);
    }
    return 0;
}

/* EXE f3948: a hit has landed: roll the damage of `weapon` (NULL = bare hands) on
 * monster `mp`, kill it or wound it, maybe make it flee, apply the glowing-hands
 * confusion.  (The to-hit roll is attmon_to_hit.) */
void attack(struct monst *mp, struct obj *weapon)
{
    int dmg;

    if (weapon == NULL) {
        dmg = rnd(2);
    } else if (weapon->olet == '/' && weapon->otyp == WA_WONDER && obj_spe(weapon) != 0) {
        if (rn2(6) == 0)
            set_spe(weapon, obj_spe(weapon) - 1);
        dmg = rn1(6, 4);
    } else if (weapon->olet == ')') {
        if ((MON_FLAGS(mp) & MF_LARGE) == 0) {
            dmg = rnd(weapon_dmg_small[weapon->otyp]);
            if (weapon->otyp == WP_FLAIL || weapon->otyp == WP_MACE)
                dmg += 1;
        } else {
            dmg = rnd(weapon_dmg_large[weapon->otyp]);
            if (weapon->otyp == WP_TWO_HANDED_SWORD)
                dmg += d(2, 6);
            else if (weapon->otyp == WP_FLAIL)
                dmg += rnd(4);
        }
        dmg += obj_spe(weapon);
    } else {
        dmg = rnd(2);
    }
    dmg = (u_dmgbonus + dmg) - u_swallowed;
    if (dmg < 1)
        dmg = 1;
    if (mp->mhp <= dmg) {
        killed(mp);
        return;
    }
    mp->mhp -= dmg;
    if (run_mode < RUN_FIGHT) {
        if (weapon == NULL || weapon == uwep || weapon->olet != ')')
            monnam("You hit %s%s!", mp);
        else
            hit_msg(weapon_name[weapon->otyp], mp);
    }
    if (rn2(25) == 0 && mp->mhp < mp->orig_hp / 2 && mp != u_stuck)
        mp->mmode = (unsigned char)((mp->mmode & ~MMODE_MSTAT_MASK) | MSTAT_FLEE);
    if (u_confuse_touch != 0 && (mp->mattr & MATTR_SPEED_MASK) != MSPEED_CONF) {
        if (--u_confuse_touch == 0)
            pline("Your hands stop glowing blue.");
        if (cell_fl(mp->mpos) & CF_CANSEE)
            pline("The %s seems confused.", MON_NAME(mp));
        mp->mattr = (unsigned char)((mp->mattr & ~MATTR_SPEED_MASK) | MSPEED_CONF);
    }
}

/* EXE f3b94: the player killed monster `mp`: experience, level gain, removal. */
void killed(struct monst *mp)
{
    unsigned short need;
    int gain;

    if (run_mode >= RUN_FIGHT)
        nomul(0);                                  /* nomul(0) */
    if (mp->mattr & MATTR_CHAM)
        mp->data = &mon[6][6];                       /* DS:25a6, the chameleon template */
    if (mp->data == &mon_extra[2]) {                 /* guard: DS:2662 */
        if (rn2(10) == 0) {
            mon_extra[2].mdefense += 1;
            if (mon_extra[2].mhd < 25)
                (&mon_extra[2])->mhd += 1;
        }
    }
    if (mp->data == &mon_extra[1]) {                 /* shopkeeper: DS:264c, gets tougher */
        mon_extra[1].mdefense += 2;
        if (mon_extra[1].mhd < 17)
            (&mon_extra[1])->mhd += 1;
    }
    if (mp == shopkeeper) {                             /* shopkeeper bookkeeping */
        shopkeeper_gone();
    }
    if (u_confuse_touch != 0 && (mp->mattr & MATTR_SPEED_MASK) != MSPEED_CONF) {
        if (--u_confuse_touch == 0)
            pline("Your hands stop glowing blue.");
    }
    if (u_stuck == mp)
        u_stuck = NULL;

    gain = MON_EXP(mp);
    u_exp += gain;
    score_add((short)(gain * 4));       /* the *4 is a 16-bit multiply, sign-extended to the 32-bit score */
    redraw_flags |= REDRAW_EXP;
    if (u_swallowed == 0) {
        monnam("You destroy %s%s!", mp);
    } else {
        u_swallowed = 0;
        doredraw(NULL);
        pline("You cut your way out!");
    }
    delmon(mp);                                      /* unlink and free the monster */

    need = (unsigned short)((1u << ((unsigned)(u_lev - 1) & 0x1f)) * 10u);   /* level 0 (drained) gives 0, as in the EXE */
    if ((unsigned short)u_exp < need)
        return;
    if ((unsigned)u_lev > 13)
        return;
    gain = rnd(10);
    if (gain < 3)
        gain = rnd(10);
    u_hpmax += gain;
    if (u_hp > 0)
        u_hp += gain;
    redraw_flags |= REDRAW_HP | REDRAW_HPMAX | REDRAW_LEVEL;
    u_tohit++;
    u_lev++;
    pline("Welcome to level %d.", u_lev);
}

/* EXE f3d28: "The <weapon> hits it." / "... hits the <monster>." */
void hit_msg(const char *what, struct monst *mp)
{
    if (!(cell_fl(mp->mpos) & CF_CANSEE))
        pline("The %s hits it.", what);
    else
        pline("The %s hits the %s.", what, MON_NAME(mp));
}

/* EXE f3d63: "The <weapon> misses it." / "... misses the <monster>." */
void miss_msg(const char *what, struct monst *mp)
{
    if (!(cell_fl(mp->mpos) & CF_CANSEE))
        pline("The %s misses it.", what);
    else
        pline("The %s misses the %s.", what, MON_NAME(mp));
}

/* EXE f3d9e: does a monster attack of level `mlev` hit you?  `dmg` is deducted from
 * your hit points on a hit; a non-zero `count_hit` bumps the per-turn hit counter.
 * A near miss may wear out (and finally shatter) the worn shield/armour piece. */
int mhitu_roll(int mlev, int dmg, int count_hit)
{
    int tmp, r;
    unsigned wear;

    if (mlev > 16)
        mlev = 16;
    /* An archer with a badly cursed bow has a negative level.  The EXE reads the word before its table, 46: the arrow always hits. */
    tmp = (mlev < 0 ? 46 : mon_tohit_base[mlev]) - u_ac;
    if (multi < 0)
        tmp += 4;
    if (u_invisible != 0)
        tmp -= 2;
    if (u_confused != 0)
        tmp += 1;
    if (u_blind != 0)
        tmp += 1;
    r = rnd(20);
    if (r <= tmp) {
        if (dmg != 0) {
            u_hp -= dmg;
            redraw_flags |= REDRAW_HP;
        }
        if (count_hit != 0)
            hit_count++;
        return 1;
    }
    if (uarms != NULL && -2 < tmp - r) {
        wear = (OBJ_LOW6(uarms)) - 1;
        if (wear == 0) {
            struct obj *shield = uarms;
            pline("Your shield shatters.");
            u_ac -= obj_spe(shield) + 2;
            useup(shield);
            uarms = NULL;
            redraw_flags |= REDRAW_AC;
        } else {
            obj_set_count(uarms, (int)wear);
        }
    }
    return 0;
}

/* EXE f3e8b: throw `obj`.  Ammunition fired from the matching wielded launcher flies
 * 20 cells, other weapons 6 (ammo without launcher 3), anything else 5.  A thrown lit
 * oil flask burns the target.  Non-weapons may be caught by monsters that like them. */
int dothrow(struct obj *obj)
{
    int lit_oil = 0;             /* thrown object is a lit flask of oil */
    int bonus = 0;               /* to-hit bonus handed to attmon_to_hit */
    int range;
    int broke;                   /* thrown ammunition breaks (is freed) */
    pos_t endpos;
    struct monst *mp;
    int wt, oil_dmg;
    struct obj thrown;           /* a copy: obj itself may be merged into a stack of the monster's and freed */

    if (u_inshop != 0) {
        pline("Some magic force prevents you!");
        return 0;
    }
    if (obj->olet == '"' && obj->otyp == TL_OIL && (obj->ofl & OF_LIT))
        lit_oil = 1;
    if (cantdrop(obj) != 0)
        return 0;

    if (obj->olet == ')') {
        if (obj->otyp < WP_DART) {                 /* ammunition: arrow, sling bullet, crossbow bolt */
            if (uwep == NULL || uwep->otyp != WP_BOW + obj->otyp) {   /* its launcher: bow, sling, crossbow */
                range = 3;
            } else {
                bonus = obj_spe(uwep);
                range = 20;
            }
        } else {
            range = 6;
        }
    } else {
        range = 5;
    }

    mp = bhit(u_dir, range, &endpos);
    if (obj->olet != '[' && OBJ_LOW6(obj) > 1)
        obj = splitobj(obj);
    wt = obj_weight(obj);
    u_wtcur -= wt;
    unlink_node(obj, &invent);

    if (mp == NULL) {                                /* nothing hit: lands at the end of the flight */
        if (lit_oil && rn2(3) != 0) {
            free(obj);                               /* the flask breaks */
            return 0;
        }
        addobj(obj, &fobj, endpos);
        if (!(cell_fl(endpos) & CF_CANSEE) || endpos == u_pos)
            levl[endpos].fl |= CF_OBJ;
        else
            show_background(endpos);
        return 0;
    }

    if (lit_oil) {
        if (attmon_to_hit(mp, obj, bonus) != 0) {
            free(obj);
            oil_dmg = 0;
            if (MON_FLAGS(mp) & MF_FIRE_HEAVY)
                oil_dmg = d(2, 8);
            if (MON_FLAGS(mp) & MF_FIRE_LIGHT)
                oil_dmg += rnd(8);
            if (mp->mhp < oil_dmg) {
                killed(mp);
            } else {
                mp->mhp -= oil_dmg;
                monnam("The oil burns %s%s", mp);
            }
            return 0;
        }
        if (rn2(3) != 0) {
            free(obj);
            return 0;
        }
    }

    thrown = *obj;
    if (range == 5) {                                /* not a weapon: a monster may pick it up */
        mon_give_obj(mp, obj);                       /* into the monster's own object list */
        if (rn2(3) == 0)
            return 0;
        switch (MON_FLAGS(mp) & MF_ITEMLIKE) {
        case MF_LIKES_NOTHING:
            return 0;
        case MF_LIKES_FOOD:
            if (thrown.olet != '%')
                return 0;
            break;
        case MF_LIKES_MAGIC:
            if (strchr("!?*=/", thrown.olet) == NULL)
                return 0;
            break;
        case MF_LIKES_ARMOR:
            if (thrown.olet != '[' || thrown.otyp == AR_LEATHER)
                return 0;
            break;
        default:
            break;
        }
        mp->mmode = (unsigned char)((mp->mmode & ~MMODE_MSTAT_MASK) | MSTAT_SLEEP);
        return 0;
    }

    if (range == 3)
        bonus -= 4;                                  /* ammo thrown without its launcher */
    if (attmon_to_hit(mp, obj, bonus) == 0) {
        addobj(obj, &fobj, endpos);     /* missed: drops at the monster's cell */
        if (levl[endpos].scrsym != MON_LETTER(mp))
            levl[endpos].fl |= CF_OBJ;
        return 0;
    }
    broke = rn2(obj->otyp <= WP_DART ? 6 : 0x28) == 0;      /* ammunition breaks */
    if (!broke)
        mon_give_obj(mp, obj);
    else
        free(obj);
    attack(mp, &thrown);                             /* the EXE reads the freed object here */
    return 0;
}
