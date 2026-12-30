/* hack.obj.c -- object use + fighting (module m2, EXE 0x2aa8-0x41da).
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

/* ---- local names for globals that hack.h still carries as gv_XXXX ---------------- */
#define u_antimagic     gv_48be  /* GUESS: DS:48be  magic resistance (magic missile/sleep/death rays) */
#define u_elemresist    gv_48bc  /* GUESS: DS:48bc  fire/cold resistance (both rays test this one) */
#define u_swallowed     gv_489c  /* DS:489c  engulfed: u_stuck is the engulfer */
#define u_tohit_bonus   gv_4890  /* DS:4890  to-hit bonus, +1 on every level gained */
#define u_dmg_bonus     gv_488e  /* DS:488e  damage bonus (strength-ring style) */
#define u_exp           gv_487e  /* DS:487e  experience points */
#define u_inshop        gv_4892  /* GUESS: DS:4892  in a shop (pickup calls addtobill, throw forbidden) */
#define u_confuse_touch gv_4894  /* DS:4894  monsters hit while this is >0 become confused ("hands glow blue") */
#define u_hungerstate   gv_4896  /* DS:4896  0 fine, 1 hungry, 2 weak, 3 fainting */
#define u_run           gv_4850  /* DS:4850  run/move mode (<4: messages are shown) */
#define u_hit_count     gv_1772  /* DS:1772  counter bumped by successful monster hits on you */
#define u_dir           gv_48d6  /* DS:48d6  direction delta chosen by getdir() */
#define u_flag_48a0     gv_48a0  /* DS:48a0  to-hit modifier for monsters (+1 against you) */
#define u_flag_48a2     gv_48a2  /* DS:48a2  to-hit modifier for monsters (-2) */
#define u_flag_48a4     gv_48a4  /* DS:48a4  to-hit modifier for monsters (+1) */
#define u_hunger_slow_a gv_48aa  /* DS:48aa  nutrition thresholds are halved if either is set */
#define u_hunger_slow_b gv_48b0  /* DS:48b0  (see add_nutrition) */
#define hunger_clock    (timers[0].when)  /* DS:4780: timer slot 0 = next hunger step */

/* redraw_flags bits seen in this module */
#define RD_HP     0x04
#define RD_AC     0x20
#define RD_HPMAX  0x08
#define RD_EXP    0x80
#define RD_HUNGER 0x100

/* object flag word (struct obj.ofl); bits 10..15 are the signed enchantment/charges */
#define OBJ_COUNT_MASK 0x003f   /* stack count (low 6 bits) */
#define OBJ_LIT        0x0040   /* burning (lit lamp / oil flask) */
#define OBJ_NOMERGE    0x0080   /* never merge with another stack */
#define OBJ_CURSED     0x0200
#define OBJ_SPE_SHIFT  10
#define OBJ_SPE_S(o)   ((int)(short)(o)->ofl >> OBJ_SPE_SHIFT)       /* signed spe */
#define OBJ_COUNT(o)   ((o)->ofl & OBJ_COUNT_MASK)

/* monster state bytes: mb4 and mb5 */
#define MB4_CONF_MASK   0x03    /* ==1: confused */
#define MB4_CONFUSED    0x01
#define MB4_CHAMELEON   0x10    /* GUESS: shape-changed chameleon: reverts to chameleon template when killed */
#define MB5_STATE_MASK  0x03    /* 0 normal, 1 fleeing, 2 busy (eating/asleep), 3 helpless */
#define MB5_FLEEING     1
#define MB5_BUSY        2
#define MB5_HELPLESS    3
#define MB5_ANGER_MASK  0x0c    /* non-zero: peaceful; cleared (with a message) when attacked */

/* monster template flags (permonst.mflags), meanings guessed from the ray/fire code */
#define MF_ITEMLIKE     0x0003  /* what kind of thrown object it likes to catch (0..3) */
#define MF_COLD_LO      0x0400  /* GUESS: weak vs. cold (3d6) */
#define MF_COLD_HI      0x0800  /* GUESS: very weak vs. cold (6d6) */
#define MF_FIRE_LO      0x1000  /* GUESS: weak vs. fire (3d6 / d8 oil) */
#define MF_FIRE_HI      0x2000  /* GUESS: very weak vs. fire (6d6 / 2d8 oil) */
#define MF_LARGE        0x4000  /* GUESS: large monster: uses the large-weapon damage table */
#define MF_NOSLEEPDEATH 0x8000  /* GUESS: immune to sleep and death rays */

#define MON_DEFENSE(m)  ((m)->mdat.m7)  /* GUESS: m7 behaves as armour class in all to-hit rolls */
#define MON_NAME(m)     ((m)->mdat.mname)
#define MON_LETTER(m)   ((m)->mdat.mlet)
#define MON_EXP(m)      ((m)->mdat.m14) /* experience value */
#define MON_FLAGS(m)    ((m)->mdat.mflags)

/* cell flag byte (levl[].fl) */
#define CELL_TYPE(p)    (cell_flags(p) & 7)  /* <5: wall/rock, >=5: open */
#define CELL_OPEN_MIN   5
#define CELL_SEEN       0x08    /* scrsym is the remembered glyph */
#define CELL_LIT        0x20    /* visible (monster / object can be seen) */
#define CELL_REDRAW     0x80    /* GUESS: needs redrawing */

/* hack.h names DS:4608 'fgold'/ DS:4604 'fobj'.  The code in this module (pickup, throw)
 * uses DS:4608 as the FLOOR OBJECT list, so the two names look swapped.  All access goes
 * through this one helper so that it is trivial to fix once hack.h is corrected. */
static struct obj **floor_objs(void)
{
    return &fobj;   /* EXE DS:4608 */
}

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
/* DS:3449: per scroll type: used by strange_feeling to decide if the scroll vanishes */
static const unsigned char scroll_vanish_tab[18] = { 7, 9, 1, 1, 6, 9, 6, 6, 6, 6, 1, 7, 7, 6, 9, 7, 5, 1 };

/* CP437 line-drawing glyphs used for ray symbols */
#define RAY_VERT  0xb3
#define RAY_HORIZ 0xc4

/* ---- list helpers (EXE library code f546 / f560 / f514) --------------------------- */
struct link { struct link *next; pos_t pos; };   /* common prefix of obj, monst, gen */

/* EXE f546: first node of the list starting at `list` whose position equals `pos` */
static void *find_at(pos_t pos, void *list)
{
    struct link *p = (struct link *)list;
    while (p != NULL && p->pos != pos)
        p = p->next;
    return p;
}

/* EXE f560: remove `node` from the singly linked list whose head is *headp */
static int unlink_node(void *node, void *headp)
{
    struct link **head = (struct link **)headp;
    struct link *p;
    if ((struct link *)node == *head) {
        *head = ((struct link *)node)->next;
        return 0;
    }
    for (p = *head; p != NULL; p = p->next)
        if (p->next == (struct link *)node) {
            p->next = ((struct link *)node)->next;
            return 0;
        }
    return 1;
}

static int cell_flags(pos_t p)
{
    if (p < 0 || p >= NCELLS)   /* the EXE would read neighbouring memory */
        return 0;
    return levl[p].fl;
}

static void obj_set_count(struct obj *o, int n)
{
    o->ofl = (unsigned short)((o->ofl & 0xffc0) | n);
}

static void obj_set_spe(struct obj *o, int spe)
{
    o->ofl = (unsigned short)((o->ofl & 0x3ff) | (spe * 0x400));
}




/* A monster's carried-object list head is struct monst +0x1e in the EXE.  hack.h cannot hold
 * a pointer there, so m5 provides accessors (mon_loot_get/set, side table in hack.mon.c). */
static void mon_give_obj(struct monst *m, struct obj *obj)
{
    struct obj *head = (m)->minvent;

    addobj(obj, &head, 0);
    (m)->minvent = head;
}

/* the ring-effect flag words DS:48a6.. indexed by ring otyp (0..13); only the ones
 * that exist in hack.h are reachable by name */
static int *ring_effect_slot(int otyp)
{
    switch (otyp) {
    case 0:  return &gv_48a6;
    case 1:  return &gv_48a8;
    case 2:  return &gv_48aa;
    case 3:  return &gv_48ac;
    case 4:  return &gv_48ae;
    case 5:  return &gv_48b0;
    case 6:  return &gv_48b2;
    case 7:  return &gv_48b4;
    case 8:  return &gv_48b6;
    case 9:  return &gv_48b8;
    case 10: return &gv_48ba;
    case 11: return &gv_48bc;
    case 12: return &gv_48be;
    default: return &gv_48c0;   /* otyp 13: NEEDS-GLOBAL */
    }
}

/* EXE f2aa8: side effects of taking a ring off.  Rings 0..13 are plain flags; rings
 * 14.. are the "+N" rings whose enchantment was added to a statistic when worn. */
void ringoff_effects(struct obj *ring)
{
    int otyp = ring->otyp;
    int spe;

    if (otyp <= 13) {
        /* a second ring of the same kind keeps the flag alive */
        if (uleft != NULL && otyp == uleft->otyp)
            return;
        if (uright == NULL || otyp != uright->otyp)
            *ring_effect_slot(otyp) = 0;
        return;
    }
    spe = OBJ_SPE_S(ring);
    switch (otyp) {
    case 14:
        gv_488a -= spe;
        gv_488c -= spe;
        setup_you();
        break;
    case 15:
        gv_488e -= spe;
        break;
    case 16:
        u_ac -= spe;
        redraw_flags |= RD_AC;
        break;
    case 17: {
        int newhp = u_hp - spe;
        u_hpmax -= spe;
        u_hp = newhp;
        if (newhp < 1)
            killer = "ring";
        redraw_flags |= RD_HP | RD_HPMAX;
        break;
    }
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
        mp = (struct monst *)find_at(pos, fmon);
        if (mp != NULL)
            break;
        range--;
        if (CELL_TYPE(pos) < CELL_OPEN_MIN) {      /* ran into a wall: stop on the last free cell */
            *endpos = pos - delta;
            return NULL;
        }
    }
    *endpos = pos;
    return mp;
}

/* EXE f2ff5: a ray of type `type` (0 magic missile, 1 fire, 2 sleep, 3 cold, 4 death,
 * 5 lightning) hits monster `mp` */
void zhitm(struct monst *mp, int type)
{
    unsigned flags;

    hit_msg(ray_name[type], mp);
    flags = MON_FLAGS(mp);
    switch (type) {
    case 0:
        mp->mhp -= d(2, 6);
        break;
    case 1:
        if (flags & MF_FIRE_HI)
            mp->mhp -= d(6, 6);
        if (flags & MF_FIRE_LO)
            mp->mhp -= d(3, 6);
        break;
    case 2:
        if (!(flags & MF_NOSLEEPDEATH))
            mp->mb5 = (unsigned char)((mp->mb5 & ~MB5_STATE_MASK) | MB5_HELPLESS);
        break;
    case 3:
        if (flags & MF_COLD_HI)
            mp->mhp -= d(6, 6);
        if (flags & MF_COLD_LO)
            mp->mhp -= d(3, 6);
        break;
    case 4:
        if (!(flags & MF_NOSLEEPDEATH))
            mp->mhp = -1;
        break;
    case 5:
        if (MON_LETTER(mp) != 'E')
            mp->mhp -= d(6, 6);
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
    case 1:  sym = RAY_VERT;  break;
    case 23: sym = RAY_HORIZ; break;
    case 24: sym = '\\';      break;
    case 22: sym = '/';       break;
    }

    for (;;) {
        for (;;) {
            if (range-- < 1) {                 /* done: erase the trail */
                for (i = 0; i < ntrail; i++)
                    put_map_char(trail[i].x, trail[i].y, trail[i].ch);
                return;
            }
            pos += delta;
            mp = (struct monst *)find_at(pos, fmon);
            if (mp == NULL) {
                if (pos == u_pos) {
                    if (rn2(20) < 21 - u_ac) {
                        range -= 2;
                        pline("The %s hits you!", ray_name[type]);
                        switch (type) {
                        case 0:
                            if (u_antimagic == 0) {
                                u_hp -= d(2, 6);
                                redraw_flags |= RD_HP;
                            }
                            break;
                        case 1:
                            if (u_elemresist == 0) {
                                u_hp -= d(6, 6);
                            } else {
                                pline("You don't feel hot!");
                                u_hp -= rnd(6);
                            }
                            redraw_flags |= RD_HP;
                            break;
                        case 2:
                            if (u_antimagic == 0)
                                nomul(-rnd(25));      /* nomul(): fall asleep */
                            break;
                        case 3:
                            if (u_elemresist == 0) {
                                u_hp -= d(6, 6);
                            } else {
                                u_hp -= rnd(6);
                                pline("You don't feel cold!");
                            }
                            redraw_flags |= RD_HP;
                            break;
                        case 4:
                            if (u_antimagic == 0 || rn2(2) != 0)
                                u_hp = -1;
                            break;
                        case 5:
                            u_hp -= d(6, 6);
                            redraw_flags |= RD_HP;
                            break;
                        }
                        if (u_hp < 1)
                            killer = ray_name[type];
                    } else {
                        pline("The %s wizzes by you!", ray_name[type]);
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
                trail[ntrail].ch = (cell_flags(pos) & CELL_SEEN) ? levl[pos].scrsym : ' ';
                ntrail++;
            }
            if (CELL_TYPE(pos) >= CELL_OPEN_MIN)
                continue;                      /* still in open space */
            break;
        }
        /* hit a wall: bounce */
        if (cell_flags(pos) & CELL_LIT)
            pline("The %s bounces!", ray_name[type]);
        adelta = delta < 0 ? -delta : delta;
        switch (adelta) {
        case 1:  alt = 23; break;
        case 22: alt = 24; break;
        case 23: alt = 23; break;
        case 24: alt = 22; break;
        }
        {
            int prev = CELL_TYPE(pos - delta);
            if (prev == CELL_TYPE(pos + alt))
                delta = alt;
            else if (prev == CELL_TYPE(pos - alt))
                delta = -alt;
            else
                delta = -delta;
        }
        adelta = delta < 0 ? -delta : delta;
        if (adelta == 24)
            sym = '\\';
        else if (adelta == 22)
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
        if ((objknown[otyp] & 2) == 0 && called_scroll[otyp] == NULL)
            docall(obj);
        r = (unsigned)rn2(100);
        if (((unsigned)scroll_vanish_tab[obj->otyp] * (unsigned)u_lev >> 1) < r) {
            pline("The scroll vanishes!");
            useup(obj);
        }
    } else {
        if ((objknown[otyp] & 1) == 0 && called_potion[otyp] == NULL)
            docall(obj);
        useup(obj);
    }
}

/* EXE f31dd: eating: add `nutrition` turns to the hunger clock (timers[0]) and move the
 * hunger state (0 fine, 1 hungry, 2 weak, 3 fainting) accordingly.  Eating more than
 * 0xabe turns beyond now makes you vomit and resets the clock to moves+500. */
void add_nutrition(int nutrition)
{
    unsigned slow = (u_hunger_slow_a == 0 && u_hunger_slow_b == 0) ? 0 : 1;
    int newclock = (int)hunger_clock + nutrition;
    int lim;

    switch (u_hungerstate) {
    case 1:
        pline("You feel ok now.");
        u_hungerstate = 0;
        redraw_flags |= RD_HUNGER;
        break;
    case 2:
        /* the original computes (condition ? 0x4b : 0x96) and then tests it against 0:
         * always non-zero, so only the "still hungry" branch is ever taken */
        lim = ((unsigned)(newclock - (int)moves) < slow) ? 0x4b : 0x96;
        if (lim == 0) {
            pline("You feel fine now.");
            u_hungerstate = 0;
        } else {
            pline("You still feel hungry.");
            u_hungerstate = 1;
        }
        losestr(-1);
        redraw_flags |= RD_HUNGER;
        break;
    case 3:
        if (nutrition < (slow == 0 ? 0x32 : 0x19)) {
            pline("You feel weak now.");
            u_hungerstate = 2;
        } else if (nutrition < (slow == 0 ? 0x96 : 0x4b)) {
            pline("You only feel hungry now.");
            u_hungerstate = 1;
            losestr(-1);
        } else {
            u_hungerstate = 0;
            losestr(-1);
            pline("You feel alert now.");
        }
        redraw_flags |= RD_HUNGER;
        newclock = (int)moves + nutrition;
        break;
    }
    if ((unsigned)(newclock - (int)moves) < 0xabf) {
        hunger_clock = (unsigned)newclock;
    } else {
        pline("You overate!  You vomit.");
        hunger_clock = moves + 500;
    }
}

/* EXE f332d: uncurse an object and raise its enchantment by one (up to +4) */
void obj_uncurse_plus(struct obj *obj)
{
    int spe;

    spe = OBJ_SPE_S(obj);
    obj->ofl &= 0xfdff;
    spe += 1;
    if (spe < 5)
        obj_set_spe(obj, spe);
}

/* EXE f336c: lower an object's enchantment by one */
void obj_enchant_minus(struct obj *obj)
{
    obj_set_spe(obj, OBJ_SPE_S(obj) - 1);
}

/* EXE f3396: the 'call' command: ask for a name and store it for the object's type
 * (only !, ?, / and = objects have name tables). */
void docall(struct obj *obj)
{
    char *name;
    char **slot;

    pline("Call it:");
    getlin();                                    /* getlin() into linebuf */
    if (linebuf[0] == '\0') {
        name = NULL;
    } else {
        name = (char *)alloc((unsigned)strlen(linebuf) + 1);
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
        return;
    }
    if (*slot != NULL)
        free((void *)*slot);
    *slot = name;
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
        if (obj->ofl & OBJ_CURSED) {
            pline("Its cursed!  You can't.");
            return 1;
        }
        uwep = NULL;
    }
    if (obj == uarms) {
        if (obj->ofl & OBJ_CURSED) {
            pline("Its cursed!  You can't.");
            return 1;
        }
        u_ac -= OBJ_SPE_S(obj) + 2;
        uarms = NULL;
        redraw_flags |= RD_AC;
    }
    if (obj->ofl & OBJ_LIT)
        unlight(obj);                               /* put out the light, cancel its timer */
    return 0;
}

/* EXE f3515: pick up the objects lying at the player's position, splitting stacks
 * that are too heavy, merging into the (class-sorted) inventory. */
void pickup(void)
{
    struct obj *prev = NULL;                 /* inventory node before `p` while scanning */
    struct obj *scan = *floor_objs();        /* continue scanning the floor list from here */
    struct obj *obj, *cur, *p;
    int wt, count, n, c;

    for (;;) {
        obj = (struct obj *)find_at(u_pos, scan);
        if (obj == NULL)
            return;
        scan = obj->nobj;
        wt = obj_weight(obj);                   /* weight of the whole stack */

        if ((unsigned)u_wtmax < (unsigned)(u_wtcur + wt)) {
            /* too heavy: can we take a part of the stack? */
            count = (int)OBJ_COUNT(obj);
            n = 0;
            if (obj->olet != '[' && count != 1 && (unsigned)u_wtmax > (unsigned)u_wtcur) {
                int per = count != 0 ? wt / count : 0;
                n = per != 0 ? (int)(((unsigned)u_wtmax - (unsigned)u_wtcur) / (unsigned)per) : 0;
            }
            if (n < 1) {
                strcpy(linebuf, "You can't lift ");
                objnam(obj, linebuf + 15);
                pline(linebuf);
                continue;
            }
            if (opt_takeask != 0) {
                snprintf(linebuf, sizeof linebuf, "Take %d of ", n);
                objnam(obj, linebuf + strlen(linebuf));
                strcat(linebuf, "  ?");
                pline(linebuf);
                c = ask_key("NnYy");
                if (c == 'n' || c == 'N')
                    continue;
                if (c == 0x1b)
                    return;
            }
            /* split n items off into a new object that goes right after the original */
            cur = (struct obj *)alloc(sizeof(struct obj));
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
                pline(linebuf);
                c = ask_key("NnYy");
                if (c == 'n' || c == 'N')
                    continue;
                if (c == 0x1b)
                    return;
            }
        }

        /* take `cur` */
        u_wtcur += wt;
        unlink_node(cur, floor_objs());
        if (u_inshop != 0)
            addtobill(cur);                    /* addtobill */
        if (invent == NULL || (unsigned char)cur->olet < (unsigned char)invent->olet) {
            cur->nobj = invent;
            invent = cur;
        } else {
            p = invent;
            for (;;) {
                if (!(cur->ofl & OBJ_NOMERGE) && merged(p, cur) != 0) {
                    obj_add_count(p, (int)OBJ_COUNT(cur));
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
        if (u_flag_48a2 != 0)
            show_background(u_pos);                  /* redraw the cell */
    }
}

/* EXE f37d8: does a thrown/zapped/wielded `weapon` (may be NULL) hit monster `mp`?
 * `tmp` is the caller's bonus.  Wakes sleeping monsters, makes peacefuls angry and
 * prints the miss message (when not running).  Returns 1 on a hit. */
int attmon_to_hit(struct monst *mp, struct obj *weapon, int tmp)
{
    int state;

    tmp += (u_tohit_bonus + 10) - (MON_DEFENSE(mp) + u_swallowed);
    if (weapon != NULL) {
        if (weapon->olet == '/' && weapon->otyp == 3 && OBJ_SPE_S(weapon) != 0) {
            tmp += 3;
        } else if (weapon->olet == ')') {
            tmp += OBJ_SPE_S(weapon);
            if (weapon->otyp == 8)
                tmp -= 1;
            else if (weapon->otyp == 9)
                tmp += 2;
        }
    }
    state = mp->mb5 & MB5_STATE_MASK;
    if (state == MB5_HELPLESS) {
        tmp += 4;
        if (rn2(26) == 0)
            mp->mb5 &= ~MB5_STATE_MASK;
    } else if (state == MB5_BUSY) {
        mp->mb5 &= ~MB5_STATE_MASK;
        tmp += 2;
    } else if (state == MB5_FLEEING) {
        tmp += 2;
    }
    if ((mp->mb5 & MB5_ANGER_MASK) >> 2 != 0) {
        monnam("%s%s gets angry.", mp);
        mp->mb5 &= ~MB5_ANGER_MASK;
    }
    if (rnd(20) <= tmp)
        return 1;
    if (u_run < 4) {
        if (weapon == uwep || weapon->olet != ')')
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
    } else if (weapon->olet == '/' && weapon->otyp == 3 && OBJ_SPE_S(weapon) != 0) {
        if (rn2(6) == 0)
            obj_set_spe(weapon, OBJ_SPE_S(weapon) - 1);
        dmg = rn1(6, 4);
    } else if (weapon->olet == ')') {
        if ((MON_FLAGS(mp) & MF_LARGE) == 0) {
            dmg = rnd(weapon_dmg_small[weapon->otyp]);
            if (weapon->otyp == 6 || weapon->otyp == 4)
                dmg += 1;
        } else {
            dmg = rnd(weapon_dmg_large[weapon->otyp]);
            if (weapon->otyp == 8)
                dmg += d(2, 6);
            else if (weapon->otyp == 6)
                dmg += rnd(4);
        }
        dmg += OBJ_SPE_S(weapon);
    } else {
        dmg = rnd(2);
    }
    dmg = (u_dmg_bonus + dmg) - u_swallowed;
    if (dmg < 1)
        dmg = 1;
    if (mp->mhp <= dmg) {
        killed(mp);
        return;
    }
    mp->mhp -= dmg;
    if (u_run < 4) {
        if (weapon == uwep || weapon->olet != ')')
            monnam("You hit %s%s!", mp);
        else
            hit_msg(weapon_name[weapon->otyp], mp);
    }
    if (rn2(25) == 0 && mp->mhp < mp->orig_hp / 2 && mp != u_stuck)
        mp->mb5 = (unsigned char)((mp->mb5 & ~MB5_STATE_MASK) | MB5_FLEEING);
    if (u_confuse_touch != 0 && (mp->mb4 & MB4_CONF_MASK) != MB4_CONFUSED) {
        if (--u_confuse_touch == 0)
            pline("Your hands stop glowing blue.");
        if (cell_flags(mp->mpos) & CELL_LIT)
            pline("The %s seems confused.", MON_NAME(mp));
        mp->mb4 = (unsigned char)((mp->mb4 & ~MB4_CONF_MASK) | MB4_CONFUSED);
    }
}

/* EXE f3b94: the player killed monster `mp`: experience, level gain, removal. */
void killed(struct monst *mp)
{
    unsigned short need;
    int gain;

    if (u_run > 3)
        nomul(0);                                  /* nomul(0) */
    if (mp->mb4 & MB4_CHAMELEON)
        mp->data = &mon[6][6];                       /* DS:25a6, the chameleon template */
    if (mp->data == &mon_extra[2]) {                 /* guard: DS:2662 */
        if (rn2(10) == 0) {
            ((struct permonst *)&mon_extra[2])->m7 += 1;     /* NEEDS-GLOBAL: mon_extra must be writable */
            if (mon_extra[2].mhd < 25)
                ((struct permonst *)&mon_extra[2])->mhd += 1;
        }
    }
    if (mp->data == &mon_extra[1]) {                 /* shopkeeper: DS:264c, gets tougher */
        ((struct permonst *)&mon_extra[1])->m7 += 2;
        if (mon_extra[1].mhd < 17)
            ((struct permonst *)&mon_extra[1])->mhd += 1;
    }
    if (mp == shopkeeper) {                             /* shopkeeper bookkeeping */
        shop_room->fl = 0;
        shopkeeper = NULL;
        shop_room = NULL;
        shop_walk_out();
        u_inshop = 0;
    }
    if (u_confuse_touch != 0 && (mp->mb4 & MB4_CONF_MASK) != MB4_CONFUSED) {
        if (--u_confuse_touch == 0)
            pline("Your hands stop glowing blue.");
    }
    if (u_stuck == mp)
        u_stuck = NULL;

    gain = MON_EXP(mp);
    u_exp += gain;
    {   /* 32-bit score kept as lo/hi words; the *4 is a 16-bit multiply sign-extended */
        unsigned short add = (unsigned short)(gain * 4);
        int ext = ((short)add < 0) ? -1 : 0;
        unsigned lo = (u_score_lo + add) & 0xffff;
        int carry = (lo < (u_score_lo & 0xffff)) ? 1 : 0;
        u_score_lo = lo;
        u_score_hi = u_score_hi + ext + carry;
    }
    redraw_flags |= RD_EXP;
    if (u_swallowed == 0) {
        monnam("You destroy %s%s!", mp);
    } else {
        u_swallowed = 0;
        doredraw();
        pline("You cut your way out!");
    }
    delmon(mp);                                      /* unlink and free the monster */

    need = (unsigned short)((1 << ((u_lev - 1) & 0x1f)) * 10);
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
    redraw_flags |= RD_HP | RD_HPMAX | 0x40;
    u_tohit_bonus++;
    u_lev++;
    pline("Welcome to level %d.", u_lev);
}

/* EXE f3d28: "The <weapon> hits it." / "... hits the <monster>." */
void hit_msg(const char *what, struct monst *mp)
{
    if (!(cell_flags(mp->mpos) & CELL_LIT))
        pline("The %s hits it.", what);
    else
        pline("The %s hits the %s.", what, MON_NAME(mp));
}

/* EXE f3d63: "The <weapon> misses it." / "... misses the <monster>." */
void miss_msg(const char *what, struct monst *mp)
{
    if (!(cell_flags(mp->mpos) & CELL_LIT))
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
    tmp = mon_tohit_base[mlev] - u_ac;
    if (multi < 0)
        tmp += 4;
    if (u_flag_48a2 != 0)
        tmp -= 2;
    if (u_flag_48a0 != 0)
        tmp += 1;
    if (u_flag_48a4 != 0)
        tmp += 1;
    r = rnd(20);
    if (r <= tmp) {
        if (dmg != 0) {
            u_hp -= dmg;
            redraw_flags |= RD_HP;
        }
        if (count_hit != 0)
            u_hit_count++;
        return 1;
    }
    if (uarms != NULL && -2 < tmp - r) {
        wear = (OBJ_COUNT(uarms)) - 1;
        if (wear == 0) {
            struct obj *shield = uarms;
            pline("Your shield shatters.");
            u_ac -= OBJ_SPE_S(shield) + 2;
            useup(shield);
            uarms = NULL;
            redraw_flags |= RD_AC;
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
    pos_t endpos;
    struct monst *mp;
    int wt, oil_dmg;

    if (u_inshop != 0) {
        pline("Some magic force prevents you!");
        return 0;
    }
    if (obj->olet == '"' && obj->otyp == 6 && (obj->ofl & OBJ_LIT))
        lit_oil = 1;
    if (cantdrop(obj) != 0)
        return 0;

    if (obj->olet == ')') {
        if (obj->otyp < 3) {
            if (uwep == NULL || uwep->otyp != obj->otyp + 11) {
                range = 3;
            } else {
                bonus = OBJ_SPE_S(uwep);
                range = 20;
            }
        } else {
            range = 6;
        }
    } else {
        range = 5;
    }

    mp = bhit(u_dir, range, &endpos);
    if (obj->olet != '[' && OBJ_COUNT(obj) > 1)
        obj = splitobj(obj);
    wt = obj_weight(obj);
    u_wtcur -= wt;
    unlink_node(obj, &invent);

    if (mp == NULL) {                                /* nothing hit: lands at the end of the flight */
        if (lit_oil && rn2(3) != 0) {
            free(obj);                               /* the flask breaks */
            return 0;
        }
        addobj(obj, floor_objs(), endpos);
        if (!(cell_flags(endpos) & CELL_LIT) || endpos == u_pos)
            levl[endpos].fl |= CELL_REDRAW;
        else
            show_background(endpos);
        return 0;
    }

    if (lit_oil) {
        if (attmon_to_hit(mp, obj, bonus) != 0) {
            free(obj);
            oil_dmg = 0;
            if (MON_FLAGS(mp) & MF_FIRE_HI)
                oil_dmg = d(2, 8);
            if (MON_FLAGS(mp) & MF_FIRE_LO)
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

    if (range == 5) {                                /* not a weapon: a monster may pick it up */
        mon_give_obj(mp, obj);                       /* into the monster's own object list */
        if (rn2(3) == 0)
            return 0;
        switch (MON_FLAGS(mp) & MF_ITEMLIKE) {
        case 0:
            return 0;
        case 1:
            if (obj->olet != '%')
                return 0;
            break;
        case 2:
            if (strchr("!?*=/", obj->olet) == NULL)
                return 0;
            break;
        case 3:
            if (obj->olet != '[' || obj->otyp == 2)
                return 0;
            break;
        }
        mp->mb5 = (unsigned char)((mp->mb5 & ~MB5_STATE_MASK) | MB5_BUSY);
        return 0;
    }

    if (range == 3)
        bonus -= 4;                                  /* ammo thrown without its launcher */
    if (attmon_to_hit(mp, obj, bonus) == 0) {
        addobj(obj, floor_objs(), endpos);     /* missed: drops at the monster's cell */
        if ((unsigned char)levl[endpos].scrsym != (unsigned char)MON_LETTER(mp))
            levl[endpos].fl |= CELL_REDRAW;
        return 0;
    }
    if (rn2(obj->otyp < 4 ? 6 : 0x28) == 0)
        free(obj);                                   /* ammunition breaks */
    else
        mon_give_obj(mp, obj);
    attack(mp, obj);
    return 0;
}
