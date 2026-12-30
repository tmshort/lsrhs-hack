/* hack.cmd.c -- command handlers (module m1, EXE 0x043c..0x2aa8)
 *
 * Reconstructed from HACK.EXE (Jay Fenlason's Hack, DOS port, Lattice C 2.1, small model).
 * Every function carries an `EXE f<addr>` tag.  Messages are the data-segment strings, the RNG
 * calls are made in the order of the EXE, arithmetic follows the 16-bit original.
 *
 * Conventions used in this file (see analysis/NOTES_m1.md):
 *   - Objects:  ofl bit layout (Lattice, MSB first):  bits 0..5 = stack count, 0x40 = lit,
 *     0x80 = unpaid/"belongs to the shop" (GUESS), 0x100 = known, 0x200 = cursed,
 *     bits 10..15 = signed 6-bit spe (enchantment / charges).
 *   - Lists: hack.h's fobj/fgold are swapped.  DS:4604 (fobj) = gold piles, DS:4608 (fgold) =
 *     floor objects.  Both are reached through the small accessors below.
 *   - Cell flag byte levl[p].fl:  &7 = cell type, 0x08 = remembered/seen, 0x10 = lit,
 *     0x20 = in view, 0x40 = needs redraw.
 *   - Global variables that still carry gv_xxxx names in hack.h get a local alias below.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hack.h"
#include "port.h"

/* ---------------------------------------------------------------------------------------
 * Local aliases for globals that hack.h only knows by DS offset
 * --------------------------------------------------------------------------------------- */
#define u_lamps        gv_4884   /* number of lit lamps/torches carried (e2f9 decrements) */
#define u_str          gv_488a   /* current strength (1..26 here) */
#define u_strmax       gv_488c   /* maximum strength */
#define u_dmgbonus     gv_488e   /* strength damage bonus (+ ring of increase damage) */
#define u_tohit        gv_4890   /* to-hit bonus: ulevel-1 + strength table (setup_you), +1 per level */
#define u_inshop       gv_4892   /* > 0 while inside a shop with a shopkeeper (wands/scrolls fizzle) */
#define u_umconf       gv_4894   /* your hands glow: number of confusing hits left */
#define u_hs           gv_4896   /* hunger state: 0 ok, 1 hungry, 2 weak, 3 fainting */
#define u_trap         gv_4898   /* stuck in a trap (cleared by tele) */
#define u_swallowed    gv_489c   /* engulfed by u_stuck */
#define u_fast_slot    gv_489e   /* timer slot of "speed" (potion of speed) */
#define u_conf_slot    gv_48a0   /* timer slot of "confused" */
#define u_invis_slot   gv_48a2   /* timer slot of "invisible" (also used as a flag) */
#define u_blind_slot   gv_48a4   /* timer slot of "blind" (also used as a flag) */
#define u_berserk_slot gv_48ae   /* timer slot of "berserk" (ring slot 4) */
#define u_seeinv_slot  gv_48b4   /* timer slot of "see invisible" (ring slot 7) */
#define u_chance_slot  gv_48b8   /* timer slot of "another chance" (ring slot 9) */
#define u_fireres      gv_48bc   /* fire/cold resistance (ring slot 11) */
#define flags_move     gv_484e   /* 0: this command does not take game time */
#define flags_mv       gv_4850   /* multi-move mode used by domove (5 = fight) (GUESS name) */
#define msgstate       gv_484a   /* message line state: 0 idle, 1 text, 2 --More--, 3 list shown */
#define lastkey        gv_48ce   /* last key typed (the command character) */
#define udelta         gv_48d6   /* direction delta (cell index units) set by getdir() */
#define fight_target   gv_1c56   /* monster picked by the fight command, read by domove */
#define hack_version_major gv_4f52
#define hack_version_minor gv_4f54
#define cornline_lines gv_4fa3   /* number of lines in the current cornline list */
#define ring_slot_13   gv_48c0   /* proto_m2.h: NEEDS-GLOBAL gv_48c0 */

/* object flag bits in ofl */
#define OF_LIT      0x40
#define OF_UNPAID   0x80     /* GUESS: shop-owned/unpaid; also "can't light" */
#define OF_KNOWN    0x100
#define OF_CURSED   0x200
#define OF_QUANMASK 0x3f

/* oiden-style bits in objknown[otyp] (DS:4de8): low nibble = identified, high nibble = "tried" */
#define ID_POTION 0x01
#define ID_SCROLL 0x02
#define ID_WAND   0x04
#define ID_RING   0x08
#define TRIED_POTION 0x10
#define TRIED_SCROLL 0x20
#define TRIED_WAND   0x40
#define TRIED_RING   0x80

/* redraw_flags bits (bot()) */
#define REDRAW_HP    0x04
#define REDRAW_HPMAX 0x08
#define REDRAW_LEVEL 0x10
#define REDRAW_AC    0x20

/* ---------------------------------------------------------------------------------------
 * Small helpers shared by the handlers
 * --------------------------------------------------------------------------------------- */

/* signed 6-bit enchantment/charge field (bits 10..15 of ofl) */
static int spe_of(const struct obj *o)
{
    int v = (o->ofl >> 10) & 0x3f;
    return v >= 32 ? v - 64 : v;
}

static void set_spe(struct obj *o, int v)
{
    o->ofl = (unsigned short)((o->ofl & 0x3ff) | (((unsigned)v & 0x3f) << 10));
}

/* floor-object list (DS:4608) and gold list (DS:4604): see the file comment */
static struct obj **floor_objs_head(void) { return &fobj; }
static struct obj *floor_objs(void) { return fobj; }
static struct gen *gold_piles(void) { return fgold; }

/* score is a 32-bit quantity kept in two 16-bit words (DS:4886/4888) */
static void add_score(unsigned n)
{
    unsigned old = u_score_lo & 0xffff;
    u_score_lo = (old + n) & 0xffff;
    if (old + n > 0xffff)
        u_score_hi++;
}

static long score_value(void)
{
    return ((long)u_score_hi << 16) | (long)(u_score_lo & 0xffff);
}

/* timer-slot helper: make the timer in `slot` fire on the next turn (EXE: timers[slot].when = moves+1) */
static void fire_timer_next_turn(int slot)
{
    if (slot > 0 && slot < NTIMER)
        timers[slot].when = moves + 1;
}

static void set_timer(int dur, timer_fn_t fn, intptr_t arg, const char *msg, int *slotp)
{
    start_timer(dur, fn, arg, msg, slotp);
}

/* ring effect slots: ring otyp 0..13 -> the int at DS:48a6 + 2*otyp (timer slot or -1 = worn ring) */
static int *ring_slot(int otyp)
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
    case 13: return &ring_slot_13;
    default: return NULL;
    }
}

/* EXE f58c-based screen helpers (scr layer): EXE keeps the cursor in scr_x/scr_y */
static void scr_goto(int x, int y)          /* EXE ef22 */
{
    scr_x = x;
    scr_y = y;
    port_gotoxy(x, y);
}

static void scr_home(void)                  /* EXE ef73 */
{
    scr_x = 0;
    scr_y = 0;
    port_gotoxy(0, 0);
}

/* EXE ef86: blank from the cursor to the end of the line (int10h AH=0Ah, 80-col spaces) and,
 * on row 0, remember the column as the end of the message text. */
static void scr_sync(void)
{
    if (scr_x != 80) {
        port_clreol();
        if (scr_y == 0)
            scr_lasty = scr_x;
    }
}

static void scr_reset(void)                 /* EXE ef39: clear screen, forget message state */
{
    port_cls();
    scr_x = 0;
    scr_y = 0;
    scr_lasty = 0;
    msgstate = 0;
    gv_48ca = 0;
    gv_48cc = 0;
}

static void wait_for_space(void)            /* EXE f34e */
{
    int c;
    do {
        c = port_getkey();
        if (c == ' ' || c == '\r' || c == '\n')
            return;
    } while (c != -1);
}

/* EXE f546: first node of a list whose +2 word (position) equals p */
static struct monst *mon_at(pos_t p)
{
    struct monst *m;
    for (m = fmon; m != NULL; m = m->nmon)
        if (m->mpos == p)
            return m;
    return NULL;
}

/* EXE f560: unlink obj from the list *head; returns 0 when found */
static int unlink_obj(struct obj *o, struct obj **head)
{
    struct obj *p;
    if (o == *head) {
        *head = o->nobj;
        return 0;
    }
    for (p = *head; p != NULL; p = p->nobj) {
        if (p->nobj == o) {
            p->nobj = o->nobj;
            return 0;
        }
    }
    return 1;
}

/* EXE e41c: call fn on every cell of the rectangle spanned by corners a and b (index units):
 * columns of (b-a)/ROWNO+1 cells, advanced one row at a time until the last cell passes b+ROWNO. */
static void for_each_cell_between(pos_t a, pos_t b, void (*fn)(pos_t))
{
    int ncol = (b - a) / ROWNO + 1;
    pos_t last;
    do {
        int n;
        last = a;
        for (n = ncol; n != 0; n--) {
            fn(last);
            last += ROWNO;
        }
        a += 1;
    } while (last < b + ROWNO);
}

/* "You see ..." helpers: predicates used by dolook (EXE DS:762 / DS:764 hold their addresses) */
static int pos_is_you(pos_t p)               /* EXE f188f */
{
    return p == u_pos;
}

static int pos_in_view(pos_t p)              /* EXE f18ac */
{
    return p != 0 && (levl[p].fl & 0x20) != 0;
}

/* EXE d245 (an unlisted helper in the m8 range): "Your <weapon> glows <colour>." */
static const char *const wepnam[14] = {      /* DS:3108 */
    "arrow", "sling bullet", "crossbow bolt", "dart", "mace", "axe", "flail",
    "long sword", "two handed sword", "dagger", "spear", "bow", "sling", "crossbow"
};

static void weapon_glows(const char *colour)
{
    pline("Your %s glows %s.", wepnam[uwep->otyp], colour);
}

/* nutrition of each food type (foodtab+4, DS:4a7e, stride 6); names are foodname[] */
static const int food_nutrition[11] = { 900, 200, 75, 40, 250, 80, 50, 50, 80, 100, 80 };

/* hunger descriptions for dohunger (DS:04ae) */
static const char *const hunger_text[6] = {
    "almost hungry", "not hungry", "far from hungry", "full", "very full", "stuffed"
};

/* scroll "vanishes" difficulty table (DS:3449, indexed by scroll otyp) */
static const unsigned char scroll_cost[18] = {
    7, 9, 1, 1, 6, 9, 6, 6, 6, 6, 1, 7, 7, 6, 9, 7, 5, 1
};

/* Cell types (levl[].fl & 7) as far as they are understood (GUESS): */
enum { CT_STONE = 0, CT_WALL = 1, CT_WALL2 = 2, CT_SDOOR = 3, CT_DOOR = 4, CT_CORR = 5,
       CT_ROOM6 = 6, CT_ROOM7 = 7 };

/* ---------------------------------------------------------------------------------------
 * 0x043c  'save'
 * --------------------------------------------------------------------------------------- */
int dosave(void)                                   /* EXE f043c */
{
    pline("Save begins...");
    if (port_savegame() == 0) {
        scr_reset();
        port_exit(0);
    } else {
        pline("Save lost!");
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x08ef  healing effect shared by the two healing potions
 * --------------------------------------------------------------------------------------- */
void potion_heal(int extra)                        /* EXE f08ef (was fn_08ef) */
{
    int heal;

    pline(extra ? "You feel much better" : "You begin to feel better");
    if (extra == 0)
        heal = u_hpmax / 3;
    else
        heal = u_hpmax / 2 + u_hpmax / 4;
    if (u_hpmax < u_hp) {
        u_hpmax += extra + 1;
        redraw_flags |= REDRAW_HPMAX;
    } else if (u_hpmax < u_hp + heal) {
        int v = extra + 1 + u_hpmax;
        redraw_flags |= REDRAW_HP | REDRAW_HPMAX;
        u_hp = v;
        u_hpmax = v;
    } else {
        u_hp += heal;
        redraw_flags |= REDRAW_HP;
    }
    if (u_blind_slot != 0)
        fire_timer_next_turn(u_blind_slot);
    if (u_conf_slot != 0)
        fire_timer_next_turn(u_conf_slot);
    cancel_slow_poison();
}

/* ---------------------------------------------------------------------------------------
 * 0x0470  'drink'
 * Potion types: 0 restore strength, 1 alcohol, 2 second sight, 3 forgetfulness,
 * 4 extra hit points, 5 invisibility, 6 fruit juice, 7 healing, 8 paralysis,
 * 9 monster detection, 10 object detection, 11 poison, 12 confusion, 13 gain strength,
 * 14 speed, 15 blindness, 16 gain level, 17 extra healing.
 * --------------------------------------------------------------------------------------- */
int dodrink(struct obj *obj)                       /* EXE f0470 */
{
    int otyp = obj->otyp;
    unsigned char *known;
    unsigned char kb;

    switch (otyp) {
    case 0:
        pline("You feel great!");
        if (u_str < u_strmax) {
            u_str = u_strmax;
            setup_you();
        }
        cancel_slow_poison();
        break;
    case 1: {
        pline("This tastes like liquid fire!");
        set_timer(d(5, 10), NULL, 0, NULL, &u_berserk_slot);
        set_timer(d(3, 8), NULL, 0, "You feel less confused now.", &u_conf_slot);
        if (u_hp < u_hpmax) {
            u_hp++;
            redraw_flags |= REDRAW_HP;
        }
        if (rn2(4) == 0) {
            pline("You pass out.");
            multi = -rnd(15);
        }
        break;
    }
    case 2:
        if (u_blind_slot != 0)
            fire_timer_next_turn(u_blind_slot);
        pline("Everything seems to glow for a second.");
        set_timer(rn1(200, 800), NULL, 0, NULL, &u_seeinv_slot);
        break;
    case 3: {
        pos_t p;
        for (p = 0; p < NCELLS; p++) {
            if ((levl[p].fl & 0x20) == 0 && (levl[p].fl & 8) != 0)
                levl[p].fl &= 0xf7;
        }
        doredraw();
        pline("You feel very forgetful.");
        useup(obj);
        return 0;
    }
    case 4:
        pline("You feel unusually powerful.");
        u_hp += u_hpmax / 2;
        redraw_flags |= REDRAW_HP;
        break;
    case 5:
        pline("You turn invisible.");
        show_background(u_pos);
        set_timer(rn1(40, 70), TIMER_FN(show_you), 0, "You are no longer invisible.",
                  &u_invis_slot);
        break;
    case 6:
        pline("This is fruit juice.");
        add_nutrition(150);
        break;
    case 7:
        potion_heal(0);
        break;
    case 8:
        pline("You are frozen!");
        nomul(-rn1(10, 13));
        break;
    case 9: {
        struct monst *m;
        if (fmon == NULL) {
            strange_feeling(obj);
            return 0;
        }
        for (m = fmon; m != NULL; m = m->nmon) {
            unsigned char b;
            m->mb4 |= 0x40;
            b = levl[m->mpos].fl;
            if ((b & 8) == 0 && (b & 0x40) == 0)
                m->mb4 |= 0x80;
            set_glyph(m->mpos, m->mdat.mlet);
        }
        pline("You sense monsters.");
        break;
    }
    case 10: {
        struct obj *o;
        if (floor_objs() == NULL) {
            strange_feeling(obj);
            return 0;
        }
        pline("You sense objects.");
        for (o = floor_objs(); o != NULL; o = o->nobj)
            if ((levl[o->opos].fl & 8) == 0)
                set_glyph(o->opos, o->olet);
        break;
    }
    case 11:
        poisoned("potion");
        if (u_hp < 1)
            killer = "poison potion";
        break;
    case 12:
        pline("What?  Where am I?");
        set_timer(rn1(7, 16), NULL, 0, "You feel less confused now.", &u_conf_slot);
        break;
    case 13:
        pline("You feel stronger!");
        if (u_str < 26) {
            u_str++;
            if (u_strmax < u_str)
                u_strmax = u_str;
            setup_you();
        }
        break;
    case 14:
        pline("You are moving faster.");
        set_timer(rn1(30, 41), NULL, 0, "You slow down.", &u_fast_slot);
        break;
    case 15:
        pline("The world goes dark.");
        make_blind(rn1(200, 400));
        break;
    case 16: {
        int num;
        unsigned newexp;
        if ((unsigned)u_lev > 13) {
            strange_feeling(obj);
            return 0;
        }
        pline("You feel more experienced.");
        num = rnd(10);
        u_hp += num;
        newexp = (((1u << ((u_lev - 1) & 0x1f)) * 10 + 1) & 0xffff);
        u_hpmax += num;
        if ((unsigned)gv_487e < newexp)
            gv_487e = (int)newexp;
        u_tohit++;
        redraw_flags |= 0xcc;
        u_lev++;
        pline("Welcome to level %d.", u_lev);
        break;
    }
    case 17:
        potion_heal(1);
        break;
    }

    /* first time this potion type is used: score +10, maybe learn / ask for a name */
    known = &objknown[otyp];
    kb = *known;
    if ((kb & TRIED_POTION) == 0) {
        *known = kb | TRIED_POTION;
        add_score(10);
        if ((kb & ID_POTION) == 0) {
            if (otyp < 4) {
                if (called_potion[otyp] == NULL)
                    docall(obj);
            } else {
                *known = kb | TRIED_POTION | ID_POTION;
            }
        }
    }
    useup(obj);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x09ba  'read'
 * Scroll types: 0 enchant armor, 1 confuse monster, 2 destroy monsters, 3 scare monsters,
 * 4 ressurection (another-chance timer), 5 remove curse, 6 enchant weapon, 7 create monster,
 * 8 damage weapon, 9 rust armor, 10 genocide, 11 light, 12 teleportation, 13 gold detection,
 * 14 identify, 15 magic mapping, 16 fire, 17 charge wand.
 * --------------------------------------------------------------------------------------- */
int doread(struct obj *obj)                        /* EXE f09ba */
{
    int otyp;
    unsigned char *known;
    unsigned char kb;
    int r;

    if (u_blind_slot != 0 || (u_lamps == 0 && (levl[u_pos].fl & 0x10) == 0)) {
        pline("It is hard to read in the dark.");
        return 0;
    }
    otyp = obj->otyp;

    switch (otyp) {
    case 0:
        if (uarm == NULL) {
            strange_feeling(obj);
            return 0;
        }
        pline("Your armor glows purple.");
        if (spe_of(uarm) < 4) {
            obj_uncurse_plus(uarm);
        } else {
            struct obj *sh = uarms;
            if (sh == NULL || spe_of(sh) > 2)
                break;
            obj_uncurse_plus(sh);
        }
        u_ac++;
        redraw_flags |= REDRAW_AC;
        break;
    case 1:
        pline("Your hands start glowing blue.");
        u_umconf += rnd(4);
        break;
    case 2: {
        struct monst *m, *next;
        for (m = fmon; m != NULL; m = next) {
            next = m->nmon;          /* the EXE reads m->nmon after the kill (freed memory) */
            if (m != shopkeeper)
                delmon(m);
        }
        pline("You hear a distant scream.");
        break;
    }
    case 3: {
        struct monst *m;
        for (m = fmon; m != NULL; m = m->nmon) {
            if (m != shopkeeper && (m->mb5 & 3) != 3) {
                m->mb5 &= 0xfc;
                m->mb5 |= 1;
            }
        }
        pline("You hear a strange warbling noise.");
        break;
    }
    case 4:
        pline("This scroll seems blank.");
        set_timer(40, NULL, 0, NULL, &u_chance_slot);
        break;
    case 5:
        pline("You feel like someone is helping you.");
        if (uleft != NULL)  uleft->ofl &= 0xfdff;
        if (uright != NULL) uright->ofl &= 0xfdff;
        if (uarm != NULL)   uarm->ofl &= 0xfdff;
        if (uwep != NULL)   uwep->ofl &= 0xfdff;
        if (uarms != NULL)  uarms->ofl &= 0xfdff;
        break;
    case 6:
        if (uwep == NULL || uwep->olet != ')') {
            strange_feeling(obj);
            return 0;
        }
        weapon_glows("green");
        obj_uncurse_plus(uwep);
        break;
    case 7:
        do {
            makemon(NULL);
        } while (fmon->mpos != 0);
        mnexto(fmon);
        break;
    case 8:
        if (uwep == NULL || uwep->olet != ')') {
            strange_feeling(obj);
            return 0;
        }
        weapon_glows("black");
        obj_enchant_minus(uwep);
        break;
    case 9:
        if (rust() != 0) {
            strange_feeling(obj);
            return 0;
        }
        break;
    case 10: {
        int n = 0;
        int c;
        struct permonst *pm;
        struct monst *m, *next;

        pline("Behold, a scroll of genocide!");
        do {
            pline("What monster (Letter)? ");
            c = ask_key(NULL);
            if (c == 1) {                       /* ^A: genocide yourself (cheat key in the EXE) */
                u_hp = -1;
                u_chance_slot = 0;
                killer = "scroll of genocide";
                return 0;
            }
            /* NOTE: hack.h declares mon[]/mon_extra[] const; they must live in writable memory */
            for (pm = (struct permonst *)&mon[0][0];
                 pm < (struct permonst *)&mon[0][0] + 56; pm++) {
                if (pm->mlet == c) {
                    pline("Farewell to all %ss.", pm->mname);
                    pm->mlet = 0;
                    n++;
                }
            }
            if (c == 0x42) {                    /* 'B': the vampire bat template (DS:2632+2) */
                ((struct permonst *)&mon_extra[0])->mlet = 0;
                n++;
            }
        } while (n == 0);
        for (m = fmon; m != NULL; m = next) {
            next = m->nmon;
            if (m->mdat.mlet == c)
                delmon(m);
        }
        break;
    }
    case 11:
        litroom();
        break;
    case 12:
        tele();
        break;
    case 13: {
        struct gen *g;
        if (gold_piles() == NULL) {
            strange_feeling(obj);
            return 0;
        }
        for (g = gold_piles(); g != NULL; g = g->ngen)
            if ((levl[g->gpos].fl & 8) == 0)
                set_glyph(g->gpos, '$');
        pline("You sense gold!");
        break;
    }
    case 14: {
        struct obj *o;
        pline("This is an identify scroll.");
        objknown[14] |= ID_SCROLL;
        o = getobj(NULL, "identify");
        if (o == NULL)
            break;
        /* class table: (class char, handler) pairs searched from the last to the first */
        switch (o->olet) {
        case '!':
            objknown[o->otyp] |= ID_POTION;
            break;
        case '?':
            objknown[o->otyp] |= ID_SCROLL;
            break;
        case '/':
            objknown[o->otyp] |= ID_WAND;
            o->ofl |= OF_KNOWN;
            break;
        case ')':
        case '[':
            o->ofl |= OF_KNOWN;
            break;
        case '=':
            if (spe_of(o) != 0)
                o->ofl |= OF_KNOWN;
            objknown[o->otyp] |= ID_RING;
            break;
        default:
            break;
        }
        prinv(o);
        break;
    }
    case 15: {
        pos_t p;
        struct monst *m;
        pline("You found a map!");
        for (p = 0; p < NCELLS; p++) {
            unsigned char fl = levl[p].fl;
            if ((fl & 7) == CT_SDOOR) {
                levl[p].fl = (unsigned char)((fl & 0xf8) | CT_DOOR);
                set_glyph(p, 0xce);
            } else if ((fl & 7) != 0 && (fl & 7) < 7 && (fl & 8) == 0) {
                mark_cell_dirty(p);
            }
        }
        if ((levl[xupstair].fl & 8) == 0)
            set_glyph(xupstair, '<');
        if (xdnstair != 0 && (levl[xdnstair].fl & 8) == 0)
            set_glyph(xdnstair, '>');
        for (m = fmon; m != NULL; m = m->nmon) {
            if ((m->mb4 & 0x40) != 0 && (levl[m->mpos].fl & 7) != 7)
                m->mb4 &= 0x7f;
        }
        break;
    }
    case 16:
        pline("The scroll erupts in a tower of flame!");
        if (u_fireres == 0) {
            int dmg = rnd(6);
            u_hpmax -= dmg;
            redraw_flags |= REDRAW_HP | REDRAW_HPMAX;
            u_hp -= dmg;
            if (u_hp < 1)
                killer = "scroll of flame";
        } else {
            pline("You are uninjured.");
        }
        break;
    case 17: {
        struct obj *w;
        pline("You can charge a wand!");
        w = getobj("/", "charge");
        if (w == NULL) {
            pline("Your hair stands on end for a moment.");
        } else {
            int n = rn1(6, 2) + spe_of(w);
            if (n > 0x1f)
                n = 0x1f;
            set_spe(w, n);
        }
        break;
    }
    }

    /* first time this scroll type is read: score +10, maybe learn / ask for a name */
    known = &objknown[obj->otyp];
    kb = *known;
    if ((kb & TRIED_SCROLL) == 0) {
        *known = kb | TRIED_SCROLL;
        add_score(10);
        if ((kb & ID_SCROLL) == 0) {
            if (obj->otyp > 8)
                *known |= ID_SCROLL;
            else if (called_scroll[obj->otyp] == NULL)
                docall(obj);
        }
    }
    r = rn2(100);
    if ((unsigned)r > (unsigned)(((unsigned)scroll_cost[obj->otyp] * (unsigned)u_lev) & 0xffff) >> 1) {
        pline("The scroll vanishes!");
        useup(obj);
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1049  'search'
 * --------------------------------------------------------------------------------------- */
int dosearch(void)                                 /* EXE f1049 */
{
    for_each_cell_between(u_pos - (ROWNO + 1), u_pos + (ROWNO + 1), search_cell);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x106c  'wear'   (armor: otyp 0 = shield, otyp 1.. = body armor, AC bonus = otyp + spe)
 * --------------------------------------------------------------------------------------- */
int dowear(struct obj *obj)                        /* EXE f106c */
{
    if (obj->otyp != 0) {
        if (uarm != NULL) {
            pline("You are wearing armor.");
            return 0;
        }
        movemon();
        movemon();
        multi = -3;
        obj->ofl |= OF_KNOWN;
        u_ac += obj->otyp;
        u_ac += spe_of(obj);
        redraw_flags |= REDRAW_AC;
        uarm = obj;
        prinv(obj);
        return 0;
    }
    /* shield */
    if (uarms == NULL) {
        u_ac += 2;
    } else {
        if ((uarms->ofl & OF_CURSED) != 0) {
            pline("Its cursed!  You can't.");
            return 0;
        }
        u_ac -= spe_of(uarms);
    }
    u_ac += spe_of(obj);
    redraw_flags |= REDRAW_AC;
    obj->ofl |= OF_KNOWN;
    uarms = obj;
    prinv(obj);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1134  unbound key
 * --------------------------------------------------------------------------------------- */
int donocmd(void)                                  /* EXE f1134 */
{
    if (lastkey < 0x20)
        pline("Unknown command '^%c'", lastkey + 0x40);
    else
        pline("Unknown command '%c'", lastkey);
    return 0;
}

int doreprint(void)                                /* EXE f1163: pline(NULL) repeats the last message */
{
    pline(NULL);
    return 0;
}

int doversion(void)                                /* EXE f1170 */
{
    pline("Hack version %d.%02d (Slak was here!)", hack_version_major, hack_version_minor);
    return 0;
}

int donull(void)                                   /* EXE f1186: 'nothing'/'rest' */
{
    return 0;
}

int doscore(void)                                  /* EXE f118b */
{
    pline("Your current score is %ld", score_value());
    return 0;
}

/* 0x11a1  'hunger' */
int dohunger(void)                                 /* EXE f11a1 */
{
    const char *state = "";

    switch (u_hs) {
    case 0: {
        unsigned idx = (unsigned short)(timers[0].when - moves) / 500u;
        if (idx > 5)
            idx = 5;
        state = hunger_text[idx];
        break;
    }
    case 1: state = "hungry"; break;
    case 2: state = "weak"; break;
    case 3: state = "fainting"; break;
    }
    pline("You are %s.", state);
    return 0;
}

int dowieldq(void)                                 /* EXE f1216: 'weapon' */
{
    if (uwep == NULL)
        pline("You aren't wielding anything.");
    else
        prinv(uwep);
    return 0;
}

int donumber(void)                                 /* EXE f1236: digit typed as a repeat count */
{
    multi = multi * 10 + lastkey - 0x2f;
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1253  'down' / 0x12f9 'up'
 * --------------------------------------------------------------------------------------- */
int dodown(void)                                   /* EXE f1253 */
{
    if (u_stuck == NULL && u_pos == xdnstair) {
        movemon();
        vision_off(u_pos, 1);
        clear_dirty_rect();
        savelev();
        dlevel++;
        getlev();
        u_pos = xupstair;
        pos2xy(u_pos);                         /* the EXE gets cx/cy as a side effect of roomat() */
        u_room = roomat(u_pos);
        u_oldy = cy;
        u_oldx = cx;
        vision_on();
        doredraw();
        return 0;
    }
    pline("You can't go down now.");
    return 0;
}

int dorings(void)                                  /* EXE f12be */
{
    if (uleft != NULL)
        prinv(uleft);
    if (uright != NULL)
        prinv(uright);
    if (msgstate != 3)
        pline("You aren't wearing any rings.");
    return 0;
}

int doup(void)                                     /* EXE f12f9 */
{
    if (u_stuck != NULL || u_pos != xupstair) {
        pline("You can't go up now.");
        return 0;
    }
    movemon();
    if (dlevel == 1)
        done("escaped");
    vision_off(u_pos, 1);
    clear_dirty_rect();
    savelev();
    dlevel--;
    getlev();
    u_pos = xdnstair;
    pos2xy(u_pos);
    u_room = roomat(u_pos);
    u_oldy = cy;
    u_oldx = cx;
    vision_on();
    doredraw();
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1374  'use'  (dispatch on the object class)
 * --------------------------------------------------------------------------------------- */
int douse(struct obj *obj)                         /* EXE f1374 */
{
    switch (obj->olet) {
    case '!':
        dodrink(obj);
        break;
    case '?':
        doread(obj);
        break;
    case '/':
        dozap(obj);
        break;
    case '*':
        pline("You have a strange feeling, but it passes.");
        break;
    case '%':
        doeat(obj);
        break;
    case '"':
        douse_tool(obj);
        break;
    case ')':
        if (obj == uwep) {
            if ((obj->ofl & OF_CURSED) != 0) {
                pline("Its cursed!  You can't.");
            } else {
                uwep = NULL;
                prinv(obj);
            }
        } else {
            dowield(obj);
        }
        break;
    case '[':
        if (obj == uarm) {
            doremove();
        } else if (obj == uarms) {
            if ((obj->ofl & OF_CURSED) != 0) {
                pline("Its cursed!  You can't.");
            } else {
                u_ac -= spe_of(obj) + 2;
                redraw_flags |= REDRAW_AC;
                uarms = NULL;
                prinv(obj);
            }
        } else {
            dowear(obj);
        }
        break;
    case '=':
        if (obj == uleft || obj == uright)
            dotakeoff(obj);
        else
            doputon(obj);
        break;
    case ',':
        dolock(obj);
        break;
    default:
        break;
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x14cf  lock/unlock a door with a key
 * --------------------------------------------------------------------------------------- */
int dolock(struct obj *key)                        /* EXE f14cf */
{
    pos_t door;
    struct room *r;
    unsigned bit;
    int idx;

    if (udelta == 0) {
        if (getdir(1) == 0)
            return 0;
    }
    door = u_pos + udelta;
    if ((levl[door].fl & 7) != CT_DOOR) {
        pline("There's no door there.");
        return 0;
    }
    r = (u_room == NULL) ? roomat(door) : u_room;
    if (r == NULL) {                               /* GUESS: the EXE dereferences without a check */
        pline("The key doesn't fit.");
        return 0;
    }

    if ((key->otyp != 7 || (r->fl & 1) != 0) && (key->otyp != 6 || (r->fl & 1) == 0)) {
        if (key->otyp > 5 || r->fl == key->otyp) {
            /* find the door in the room's door list (w[0..5]); w[6] is the locked-door bit mask */
            for (idx = 0; idx < 6 && r->w[idx] != door; idx++)
                ;
            bit = 1u << (idx & 0x1f);              /* GUESS: the EXE has no bound on the search */
            if ((bit & (unsigned)r->w[6]) == 0) {
                r->w[6] |= (int)bit;
                pline("The door is now %slocked.", "");
            } else {
                r->w[6] &= ~(int)bit;
                pline("The door is now %slocked.", "un");
            }
            return 0;
        }
    }
    pline("The key doesn't fit.");
    return 0;
}

int dolist(struct obj *obj)                        /* EXE f15f7 */
{
    prinv(obj);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1604  'take off' (ring) / 0x1660 'put on' (ring) / 0x17f4 'remove' (armor)
 * --------------------------------------------------------------------------------------- */
int dotakeoff(struct obj *obj)                     /* EXE f1604 */
{
    if ((obj->ofl & OF_CURSED) != 0) {
        pline("Its cursed!  You can't.");
        return 0;
    }
    if (obj == uleft)
        uleft = NULL;
    else
        uright = NULL;
    prinv_wearing(obj);
    ringoff_effects(obj);
    return 0;
}

int doputon(struct obj *obj)                       /* EXE f1660 */
{
    int otyp;
    int *slot;

    if (uleft != NULL && uright != NULL) {
        pline("You are wearing two rings.");
        return 0;
    }
    if (uleft == NULL) {
        if (uright == NULL) {
            int c;
            pline("Right or Left? ");
            c = ask_key("RrLl");
            if (c == 0x1b)
                return 0;
            if (c == 'l' || c == 'L')
                uleft = obj;
            else
                uright = obj;
        } else {
            uleft = obj;
        }
    } else {
        uright = obj;
    }

    otyp = obj->otyp;
    if ((objknown[otyp] & TRIED_RING) == 0) {
        objknown[otyp] |= TRIED_RING;
        add_score(10);
    }
    if (otyp < 0xe || otyp > 0x11) {
        slot = ring_slot(otyp);
        if (slot != NULL) {
            if (*slot != 0 && *slot != -1)
                timers[*slot].when = 0;
            *slot = -1;
        }
    } else {
        switch (otyp) {
        case 0xe:                                  /* gain strength */
            u_str += spe_of(obj);
            u_strmax += spe_of(obj);
            setup_you();
            break;
        case 0xf:                                  /* increase damage */
            u_dmgbonus += spe_of(obj);
            break;
        case 0x10:                                 /* protection */
            u_ac += spe_of(obj);
            redraw_flags |= REDRAW_AC;
            break;
        case 0x11: {                               /* increase hit points */
            int v = spe_of(obj) + u_hp;
            redraw_flags |= REDRAW_HP | REDRAW_HPMAX;
            u_hpmax += spe_of(obj);
            u_hp = v;
            if (v < 1)
                killer = "cursed ring";
            break;
        }
        }
    }
    prinv(obj);
    return 0;
}

int doremove(void)                                 /* EXE f17f4: take off the body armor */
{
    struct obj *a = uarm;

    if (a == NULL) {
        pline("Not wearing any!");
        return 0;
    }
    if ((a->ofl & OF_CURSED) == 0) {
        movemon();
        movemon();
        nomul(-3);
        u_ac -= a->otyp + spe_of(a);
        redraw_flags |= REDRAW_AC;
        uarm = NULL;
        prinv_wearing(a);
        return 0;
    }
    pline("Its cursed!  You can't.");
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x186a 'small view', 0x187c 'view'
 * --------------------------------------------------------------------------------------- */
int dosmallview(void)                              /* EXE f186a */
{
    dolook(pos_is_you, 0);
    return 0;
}

int doview(void)                                   /* EXE f187c */
{
    dolook(pos_in_view, 1);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x18d1  'fight' / 'kill'
 * --------------------------------------------------------------------------------------- */
int dofight(void)                                  /* EXE f18d1 */
{
    pos_t target = u_pos + udelta;
    struct monst *m = mon_at(target);

    if (m == NULL || levl[target].scrsym != m->mdat.mlet) {
        pline("No monster there.");
        multi = 0;
        flags_move = 0;
        return 0;
    }
    fight_target = m;
    if (u_berserk_slot != 0)
        flags_mv = 5;
    domove();
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x193e  look at everything satisfying pred (positions); wait != 0: reset the message line after
 * --------------------------------------------------------------------------------------- */
void dolook(int (*pred)(pos_t), int wait)          /* EXE f193e */
{
    struct gen *tr, *g;
    struct monst *m;
    struct obj *o;
    int found;

    if (u_swallowed != 0) {
        const char *name = u_stuck->mdat.mname;
        pline("You see %s %s", an(name), name);
        return;
    }
    found = 0;
    if (pred(xupstair) != 0) {
        pline("You see the up staircase.  (<).");
        dodescribe_under(xupstair);
        found = 1;
    }
    if (pred(xdnstair) != 0) {
        pline("You see the down staircase.  (>).");
        dodescribe_under(xdnstair);
        found++;
    }
    for (tr = ftrap; tr != NULL; tr = tr->ngen) {
        if (pred(tr->gpos) != 0 && (tr->gflag & 0x100) != 0) {
            pline("You see a%s.  (^).", trapname_p[tr->gflag & 0xfeff]);
            dodescribe_under(tr->gpos);
            found++;
        }
    }
    for (m = fmon; m != NULL; m = m->nmon) {
        if (pred(m->mpos) != 0 && (u_seeinv_slot != 0 || (m->mb4 & 8) == 0)) {
            const char *name = m->mdat.mname;
            pline("You see %s %s. (%c)", an(name), name, m->mdat.mlet);
            dodescribe_under(m->mpos);
            found++;
        }
    }
    for (o = floor_objs(); o != NULL; o = o->nobj) {
        if (pred(o->opos) != 0) {
            char *end;
            strcpy(linebuf, "You see ");
            objnam(o, linebuf + 8);
            end = linebuf + strlen(linebuf);
            if (o->olet == '%')
                strcpy(end, "  (%%).");
            else
                snprintf(end, sizeof linebuf - (size_t)(end - linebuf), "  (%c).", o->olet);
            pline(linebuf);
            dodescribe_under(o->opos);
            found++;
        }
    }
    for (g = gold_piles(); g != NULL; g = g->ngen) {
        if (pred(g->gpos) != 0) {
            pline("You see %u gold pieces.  ($).", g->gflag);
            dodescribe_under(g->gpos);
            found++;
        }
    }
    if (found == 0) {
        pline("You don't see anything.");
    } else if (wait != 0) {
        scr_home();
        scr_sync();
        gv_48ca = 0;
        gv_48cc = 0;
        msgstate = 0;
    }
}

/* 0x1b82  after a "You see ..." line: park the cursor on the thing and wait */
void dodescribe_under(pos_t p)                     /* EXE f1b82 */
{
    if (lastkey == 'V')
        return;
    if (p == u_pos)
        pline("(Under you)");
    pline("--More--");
    scr_sync();
    pos2xy(p);
    scr_goto(cx, cy + 1);
    wait_for_space();
    msgstate = 2;
}

/* 0x1bd6  'describe' (discoveries) */
int dodescribe(void)                               /* EXE f1bd6 */
{
    int c;

    pline("Which? (!?/= or space)  ");
    c = ask_key("!?/= ");
    if (c == 0x1b)
        return 0;
    if (c == ' ' || c == '!')
        discover_class(18, ID_POTION, potion_name, (const char *const *)called_potion, "potion");
    if (c == ' ' || c == '?')
        discover_class(18, ID_SCROLL, scroll_name, (const char *const *)called_scroll, "scroll");
    if (c == ' ' || c == '/')
        discover_class(18, ID_WAND, wand_name, (const char *const *)called_wand, "wand");
    if (c == ' ' || c == '=')
        discover_class(18, ID_RING, ring_name, (const char *const *)called_ring, "ring");
    cornline(NULL, 1);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1ca4  'eat'   (food types: 0 ration, 1 tripe, 2 jerky, 3 dead lizard, 4 steak, 5 orange,
 *                  6 apple, 7 pear, 8 banana, 9 spinach, 10 egg)
 * --------------------------------------------------------------------------------------- */
int doeat(struct obj *obj)                         /* EXE f1ca4 */
{
    int otyp = obj->otyp;
    int t;

    useup(obj);
    if (otyp == 1 || otyp == 3 || rn2(8) == 0) {
        pline(otyp == 1 ? "Eych!  Dog food!" : "Blecch!  Rotten food!");
        t = rn2(5);
        if (t == 2) {
            pline("The world spins and goes dark.");
            nomul(-rnd(10));
        } else if (t == 1) {
            pline("Everything suddenly goes dark.");
            make_blind(d(2, 10));
        } else if (t == 0) {
            pline("You feel rather light headed.");
            set_timer(d(2, 4), NULL, 0, "You feel less confused now.", &u_conf_slot);
        }
        add_nutrition(food_nutrition[otyp] / 4);
        return 0;
    }
    if (otyp == 0) {
        int left = (int)timers[0].when - (int)moves;    /* hunger clock: turns until hungry */
        if (u_hs == 0) {
            if (left < 500) {
                pline("That food really hit the spot!");
            } else if (left < 1000) {
                pline("That satiated your stomach!");
            } else if (left < 0x6d6) {
                pline("You feel rather overfull now.");
                nomul(-2);
            } else {
                pline("You can barely stuff that food down.");
                nomul(-5);
            }
        }
    } else {
        if (u_hs == 0)
            pline("That %s was delicious!", foodname[otyp]);
        if (otyp == 9) {
            if (rn2(3) != 0) {
                if (u_str == u_strmax)
                    u_strmax++;
                losestr(-1);
            }
        } else if (otyp == 4 && rn2(2) != 0) {
            if (u_str == u_strmax)
                u_strmax++;
            losestr(-1);
        }
    }
    add_nutrition(food_nutrition[otyp]);
    return 0;
}

/* 0x1e7f  'wield' */
int dowield(struct obj *obj)                       /* EXE f1e7f */
{
    if (uwep != NULL && (uwep->ofl & OF_CURSED) != 0) {
        pline("Its cursed!  You can't.");
        return 0;
    }
    if (obj->olet == '"' || obj->olet == '[') {
        pline("You can't wield that.");
        return 0;
    }
    uwep = obj;
    prinv(obj);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1ed8  'zap'
 * Wand types: 0 light, 1 secret door+trap detection, 2 create monster, 3 wonder, 4 digging,
 * 5 striking, 6 slow monster, 7 speed monster, 8 frighten monster, 9 cancelation,
 * 10 teleport monster, 11 monster invisibility, 12 polymorph, 13..17 rays (fire, sleep, cold,
 * death, lightning).
 * --------------------------------------------------------------------------------------- */
int dozap(struct obj *obj)                         /* EXE f1ed8 */
{
    int spe;
    int otyp;
    int type;
    struct monst *tgt = NULL;
    pos_t endpos;

    if (u_inshop != 0 || (spe = spe_of(obj)) == 0) {
        pline("Nothing happens.");
        return 0;
    }
    otyp = obj->otyp;
    if (otyp > 2 && getdir(1) == 0) {
        flags_move = 0;
        return 0;
    }
    set_spe(obj, spe - 1);
    if ((objknown[otyp] & TRIED_WAND) == 0) {
        objknown[otyp] |= TRIED_WAND;
        add_score(10);
        if (otyp < 5 || otyp > 11)
            objknown[otyp] |= ID_WAND;
    }
    type = otyp;
    if (type == 3)
        type = rn2(18);
    if (type > 4 && type < 0xd) {
        tgt = bhit(udelta, rn1(8, 8), &endpos);
        if (type > 5) {
            pline("Gzap!");
            if (tgt != NULL && tgt->data == &mon_extra[1] && rn2(3) != 0)
                return 0;
        }
        if (tgt == NULL)
            return 0;
    }

    switch (type) {
    case 0:
        litroom();
        break;
    case 1:
        if (ftrap == NULL) {
            pline("You have a strange feeling, but it passes.");
        } else {
            struct gen *t;
            for (t = ftrap; t != NULL; t = t->ngen) {
                t->gflag |= 0x100;
                if (levl[t->gpos].scrsym == 0xb0 || levl[t->gpos].scrsym == 0xb1)
                    set_glyph(t->gpos, '^');
            }
        }
        break;
    case 2:
        do {
            makemon(NULL);
        } while (fmon->mpos != 0);
        mnexto(fmon);
        break;
    case 3:
        pline("You hear a 'Tweep!'");
        break;
    case 4: {                                      /* digging */
        pos_t p = u_pos;
        int n = rn1(15, 5);
        for (;;) {
            int left = n - 1;
            unsigned char fl;
            if (left == 0 || !(p >= 0 && p < NCELLS - 1))
                break;
            pos2xy(p);
            if (cy == 0x16 || cx == 0x4f)
                break;
            fl = levl[p].fl;
            switch (fl & 7) {
            case 0:
                levl[p].fl = (unsigned char)((fl & 0xf8) | CT_ROOM6);
                set_glyph(p, 0xb1);
                break;
            case 1:
                n = 1;
                left = 1;
                break;
            case 2:
                if (dodoor(p) == p) {
                    levl[p].fl = (unsigned char)((fl & 0xf8) | CT_CORR);
                    set_glyph(p, 0xb1);
                } else {
                    n = 1;
                    left = 1;
                }
                break;
            case 4:
                left = n;                          /* corridor: digging strength not used up */
                /* fall through */
            case 3:
                levl[p].fl = (unsigned char)((fl & 0xf8) | CT_CORR);
                set_glyph(p, 0xb1);
                break;
            default:                                /* 5, 6, 7: nothing to dig */
                left = n;
                break;
            }
            n = left;
            p += udelta;
        }
        break;
    }
    case 5:                                        /* striking */
        if (rnd(20) < 20 - (tgt->mdat.m7 | (tgt->mdat.m8 << 8))) {
            int dmg = d(2, 12);
            tgt->mhp -= dmg;
            if (tgt->mhp < 1)
                killed(tgt);
            else
                hit_msg("wand", tgt);
        } else {
            miss_msg("wand", tgt);
        }
        break;
    case 6:                                        /* slow monster */
        tgt->mb4 = (tgt->mb4 & 0xfc) | 2;
        break;
    case 7:                                        /* speed monster */
        tgt->mb4 = (tgt->mb4 & 0xfc) | 3;
        break;
    case 8:                                        /* frighten monster */
        tgt->mb5 = (tgt->mb5 & 0xfc) | 1;
        break;
    case 9:                                        /* cancelation */
        tgt->mb4 |= 0x20;
        break;
    case 10:                                       /* teleport monster */
        rloc(tgt);
        break;
    case 11:                                       /* monster invisibility */
        tgt->mb4 |= 8;
        if ((levl[tgt->mpos].fl & 0x20) != 0)
            show_background(tgt->mpos);
        break;
    case 12: {                                     /* polymorph */
        int lvl = rn2(8);
        int idx = rn2(7);
        newcham(tgt, &mon[lvl][idx]);
        if (rn2(5) == 0)
            tgt->mb4 |= 0x10;
        break;
    }
    default: {                                     /* rays */
        int range = rn1(10, 5);
        buzz(type - 0xd, u_pos, udelta, range + 0x24 - type * 2);
        break;
    }
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x233b  use a magic item/tool (class '"'):
 *   0 sphere of power, 1 mirror, 2 cross, 3 tinderbox, 4 lantern, 5 torch, 6 flask of oil
 * --------------------------------------------------------------------------------------- */

/* call the per-monster attack hook of m (word just before mdat.attk in attk_tab) */
static void call_gaze_hook(struct monst *m, int when)
{
    unsigned short code = attk_tab[(m->mdat.attk - 0x1fa4) / 2 - 1];
    mattk_fn_t fn = mattk_fn_from_code(code);
    if (fn != NULL) {
        mtmp = m;
        ((int (*)(int))fn)(when);
    }
}

void douse_tool(struct obj *obj)                   /* EXE f233b (was fn_233b) */
{
    struct obj *o;
    struct monst *m, *next;
    int c;

    switch (obj->otyp) {
    case 0: {                                      /* sphere of power */
        int charges = spe_of(obj);
        if (charges == 0) {
            pline("The sphere crumbles into dust!");
            useup(obj);
        } else {
            set_spe(obj, charges - 1);
            for (m = fmon; m != NULL; m = next) {
                next = m->nmon;
                if (m != shopkeeper && rn2(2) != 0)
                    delmon(m);
            }
        }
        return;
    }
    case 1:                                        /* mirror */
        for (m = fmon; m != NULL; m = m->nmon) {
            if ((levl[m->mpos].fl & 0x20) != 0 && (m->mdat.mflags & 0x40) != 0 &&
                (m->mb4 & 0x20) == 0) {
                call_gaze_hook(m, 4);
            }
        }
        if (msgstate != 3)
            pline("Nothing happens.");
        return;
    case 2:                                        /* cross */
        for (m = fmon; m != NULL; m = m->nmon) {
            if ((levl[m->mpos].fl & 0x20) != 0 && (m->mdat.mflags & 0x8000) != 0 &&
                rn2(2) != 0) {
                monnam("%s%s is frightened off.", m);
                m->mb5 = (m->mb5 & 0xfc) | 1;
            }
        }
        if (msgstate != 3)
            pline("Nothing happens.");
        return;
    case 4:
    case 5:                                        /* lantern / torch */
        if ((obj->ofl & OF_LIT) == 0) {
            pline("You must use a tinderbox to light things.");
            return;
        }
        pline("light or put out?");
        c = ask_key("LlPp");
        if (c == 'P' || c == 'p') {
            unlight(obj);
            prinv(obj);
            return;
        }
        if (c == 0x1b) {
            flags_move = 0;
            multi = 0;
            return;
        }
        /* fall through: light something with it */
    case 3:                                        /* tinderbox */
        o = getobj(":", "light");
        if (o == NULL) {
            flags_move = 0;
            multi = 0;
            return;
        }
        if ((o->ofl & OF_UNPAID) != 0) {
            pline("You can't light that");
            return;
        }
        if (o->otyp == 6 || o->otyp == 5) {
            if ((o->ofl & OF_QUANMASK) > 1)
                o = splitobj(o);
        } else if (o->otyp != 4) {
            pline("You can't light that");
            return;
        }
        {
            int lit = u_lamps++;
            if (lit == 0)
                vision_on();
        }
        o->ofl |= OF_LIT;
        set_timer(o->otyp == 6 ? rn1(6, 7) : 0x23, TIMER_FN(lamp_tick), (intptr_t)o, NULL, NULL);
        prinv(o);
        return;
    case 6:                                        /* flask of oil */
        if ((obj->ofl & OF_LIT) == 0) {
            if ((obj->ofl & OF_UNPAID) != 0) {
                pline("Some magic force prevents you!");
                return;
            }
            o = getobj(";", "fill");
            if (o == NULL) {
                flags_move = 0;
                multi = 0;
            } else {
                unsigned short f = o->ofl;
                o->ofl = (unsigned short)((f & 0xff) | ((((f >> 8) & 0xff) + 0x32) << 8));
                useup(obj);
                prinv(o);
            }
        } else {
            unlight(obj);
            prinv(obj);
        }
        return;
    default:
        return;
    }
}

/* ---------------------------------------------------------------------------------------
 * 0x2668  'help'
 * --------------------------------------------------------------------------------------- */
int dohelp(void)                                   /* EXE f2668 */
{
    int fd;
    int eof, lines;
    char ch = '\n';

    fd = port_open(HACK_HELPFILE, 'r');
    if (fd < 0) {
        pline("Can't open help file!");
        return 0;
    }
    scr_reset();
    eof = 0;
    lines = 0;
    while (eof == 0) {
        do {
            int n = port_read(fd, &ch, 1);
            if (n < 1) {
                eof++;
                if (ch != '\n')
                    ch = '\n';       /* the EXE would reuse the stale character here */
            }
            port_putch(ch);
        } while (ch != '\n');
        lines++;
        if (lines == 0x18) {
            int k;
            port_puts("Type q to quit or anything else to continue: ");
            k = port_getkey();
            if (k == 'q')
                break;
            lines = 0;
            scr_reset();
        }
    }
    port_close(fd);
    port_puts("--Type space to continue--");
    wait_for_space();
    doredraw();
    return 0;
}

/* 0x270a  'get' */
int doget(void)                                    /* EXE f270a */
{
    pickup();
    if (msgstate < 2)
        pline("There's nothing here.");
    return 0;
}

int doweight(void)                                 /* EXE f2728 */
{
    pline("You are carrying %d (%d max)", u_wtcur, u_wtmax);
    return 0;
}

int doinv(void)                                    /* EXE f273e */
{
    if (invent == NULL) {
        pline("You are empty handed.");
        return 0;
    }
    listinv(NULL);
    cornline(NULL, 1);
    return 0;
}

int dounpaid(void)                                 /* EXE f2772 */
{
    listinv("$");
    if (cornline_lines == 0)
        pline("You have nothing that is unpaid.");
    else
        cornline(NULL, 1);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x27a4  'drop'
 * --------------------------------------------------------------------------------------- */
int dodrop(struct obj *obj)                        /* EXE f27a4 */
{
    int on_list = 1;                    /* obj is still the original inventory node */
    int wt;

    if ((obj->ofl & OF_QUANMASK) > 1 && (obj->ofl & OF_UNPAID) == 0 && obj->olet != '[') {
        int key;
        int n;
        const char *s;

        pline("Drop how many? (%d max)?", obj->ofl & OF_QUANMASK);
        key = getlin();
        if (linebuf[0] == '\0') {
            if (key != '\r' && key != '\n') {
                multi = 0;
                flags_move = 0;
                return 0;
            }
            n = obj->ofl & OF_QUANMASK;
        } else {
            n = 0;
            for (s = linebuf; *s > '/' && *s < ':'; s++)
                n = n * 10 + *s - '0';
            if (n < 1 || (int)(obj->ofl & OF_QUANMASK) < n) {
                pline("You can't drop that many!");
                multi = 0;
                flags_move = 0;
                return 0;
            }
        }
        if (n != (int)(obj->ofl & OF_QUANMASK)) {
            struct obj *part = (struct obj *)alloc(sizeof(struct obj));
            *part = *obj;
            obj_add_count(obj, -n);
            part->ofl = (unsigned short)((part->ofl & 0xffc0) | n);
            on_list = 0;
            obj = part;
        }
    }
    if (cantdrop(obj) != 0)
        return 0;
    if (on_list)
        unlink_obj(obj, &invent);
    strcpy(linebuf, "You dropped ");
    objnam(obj, linebuf + 12);
    pline(linebuf);
    if (u_inshop != 0)
        sellobj(obj);
    wt = obj_weight(obj);
    u_wtcur -= wt;
    if (u_swallowed == 0) {
        addobj(obj, floor_objs_head(), u_pos);
        if (u_invis_slot != 0)
            set_glyph(u_pos, obj->olet);
    } else {
        struct obj *loot = (u_stuck)->minvent;
        addobj(obj, &loot, 0);
        (u_stuck)->minvent = loot;
    }
    return 0;
}

/* 0x297e  'options' */
int dooptions(void)                                /* EXE f297e */
{
    pline("Set:  ");
    getlin();
    doset1(linebuf);
    return 0;
}

int doarmor(void)                                  /* EXE f2998 */
{
    if (uarm != NULL)
        prinv(uarm);
    if (uarms != NULL)
        prinv(uarms);
    if (msgstate != 3)
        pline("You aren't wearing anything.");
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x29d3  lose (n > 0) or gain (n < 0) strength; n == 0 is death by "slow poison"
 * --------------------------------------------------------------------------------------- */
void losestr(int n)                                /* EXE f29d3 (was losestr) */
{
    int old;

    if (n == 0) {
        u_hp = -1;
        killer = "slow poison";
        return;
    }
    old = u_str;
    u_str = old - n;
    if (n < 0 && u_strmax < old - n)
        u_str = u_strmax;
    setup_you();
}

/* ---------------------------------------------------------------------------------------
 * 0x2a15  "You were wearing (x) <object>." -- letter of obj in the inventory list
 * --------------------------------------------------------------------------------------- */
void prinv_wearing(struct obj *obj)                /* EXE f2a15 (was prinv_wearing) */
{
    int letter = 'a';
    int wraps = 0;
    struct obj *o;
    char *end;

    for (o = invent; o != obj; o = o->nobj) {
        int nxt = letter + 1;
        if (letter == 'z') {
            letter = 'A';
        } else {
            letter = nxt;
            if (nxt == '[') {
                letter = 'a';
                wraps++;
            }
        }
    }
    if (wraps == 0)
        snprintf(linebuf, sizeof linebuf, "You were wearing (%c) ", letter);
    else
        snprintf(linebuf, sizeof linebuf, "You were wearing (%d%c) ", wraps, letter);
    end = eos(linebuf);
    objnam(obj, end);
    pline(linebuf);
}

/* ---- legacy names still referenced by other modules' older code ----------------------- */
