/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.cmd.c -- command handlers (EXE 0x043c..0x2aa8)
 *
 * Reconstructed from HACK.EXE (Jay Fenlason's Hack, DOS port, Lattice C 2.1, small model).
 * Every function carries an `EXE f<addr>` tag.  Messages are the data-segment strings, the RNG
 * calls are made in the order of the EXE, arithmetic follows the 16-bit original.
 *
 * Conventions used in this file (see analysis/NOTES_m1.md):
 *   - Objects:  ofl bit layout (Lattice, MSB first):  bits 0..5 = stack count, 0x40 = lit,
 *     0x80 = unpaid (on the shop bill), 0x100 = known, 0x200 = cursed,
 *     bits 10..15 = signed 6-bit spe (enchantment / charges).
 *   - Lists: fgold (DS:4604) = gold piles, fobj (DS:4608) = floor objects.
 *   - Cell flag byte levl[p].fl:  &7 = cell type, 0x08 = remembered/seen, 0x10 = lit,
 *     0x20 = in view, 0x40 = needs redraw.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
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
#include "hack.save.h"
#include "port.h"

/* functions used before their definition below */
static int dolock(struct obj *key);
static void dolook(int (*pred)(pos_t), int wait);
static void dodescribe_under(pos_t p);
static void douse_tool(struct obj *obj);
static void prinv_wearing(struct obj *obj);

/* ---------------------------------------------------------------------------------------
 * Local aliases for globals that hack.h only knows by DS offset
 * --------------------------------------------------------------------------------------- */

/* object flag bits in ofl */

/* oiden-style bits in objknown[otyp] (DS:4de8): low nibble = identified, high nibble = "tried" */

/* redraw_flags bits (bot()) */

/* ---------------------------------------------------------------------------------------
 * Small helpers shared by the handlers
 * --------------------------------------------------------------------------------------- */

static struct gold *gold_piles(void) { return fgold; }

/* score is a 32-bit quantity kept in two 16-bit words (DS:4886/4888) */
/* timer-slot helper: make the timer in `slot` fire on the next turn (EXE: timers[slot].when = moves+1) */
static void fire_timer_next_turn(int slot)
{
    if (slot > 0 && slot < NTIMER)
        timers[slot].when = moves + 1;
}

/* "You see ..." helpers: predicates used by dolook (EXE DS:762 / DS:764 hold their addresses) */
static int pos_is_you(pos_t p)               /* EXE f188f */
{
    return p == u_pos;
}

static int pos_in_view(pos_t p)              /* EXE f18ac */
{
    return p != 0 && (levl[p].fl & CF_CANSEE) != 0;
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

/* ---------------------------------------------------------------------------------------
 * 0x043c  'save'
 * --------------------------------------------------------------------------------------- */
int dosave(struct obj *unused_obj UNUSED)                                   /* EXE f043c */
{
    pline("Save begins...");
    if (port_savegame() == 0) {
        scr_clear();
        port_exit(0);
    } else {
        doredraw(NULL);
        pline("Save lost!");
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x08ef  healing effect shared by the two healing potions
 * --------------------------------------------------------------------------------------- */
static void potion_heal(int extra)                        /* EXE f08ef */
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
    if (u_blind != 0)
        fire_timer_next_turn(u_blind);
    if (u_confused != 0)
        fire_timer_next_turn(u_confused);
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
    case PO_RESTORE_STRENGTH:
        pline("You feel great!");
        if (u_str < u_strmax) {
            u_str = u_strmax;
            setup_you();
        }
        cancel_slow_poison();
        break;
    case PO_ALCOHOL: {
        pline("This tastes like liquid fire!");
        start_timer(d(5, 10), NULL, 0, NULL, &u_berserk);
        start_timer(d(3, 8), NULL, 0, "You feel less confused now.", &u_confused);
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
    case PO_SECOND_SIGHT:
        if (u_blind != 0)
            fire_timer_next_turn(u_blind);
        pline("Everything seems to glow for a second.");
        start_timer(rn1(200, 800), NULL, 0, NULL, &u_see_invisible);
        break;
    case PO_FORGETFULNESS: {
        pos_t p;
        for (p = 0; p < NCELLS; p++) {
            if ((levl[p].fl & CF_CANSEE) == 0 && (levl[p].fl & CF_SEEN) != 0)
                levl[p].fl &= BITS_NOT(CF_SEEN);
        }
        doredraw(NULL);
        pline("You feel very forgetful.");
        useup(obj);
        return 0;
    }
    case PO_EXTRA_HIT_POINTS:
        pline("You feel unusually powerful.");
        u_hp += u_hpmax / 2;
        redraw_flags |= REDRAW_HP;
        break;
    case PO_INVISIBILITY:
        pline("You turn invisible.");
        show_background(u_pos);
        start_timer(rn1(40, 70), timer_show_you, 0, "You are no longer invisible.",
                  &u_invisible);
        break;
    case PO_FRUIT_JUICE:
        pline("This is fruit juice.");
        add_nutrition(150);
        break;
    case PO_HEALING:
        potion_heal(0);
        break;
    case PO_PARALYSIS:
        pline("You are frozen!");
        nomul(-rn1(10, 13));
        break;
    case PO_MONSTER_DETECTION: {
        struct monst *m;
        if (fmon == NULL) {
            strange_feeling(obj);
            return 0;
        }
        for (m = fmon; m != NULL; m = m->nmon) {
            unsigned char b;
            m->mattr |= MATTR_DETECTED;
            b = levl[m->mpos].fl;
            if ((b & 8) == 0 && (b & 0x40) == 0)
                m->mattr |= MATTR_UNSEEN_CELL;
            set_glyph(m->mpos, m->mdat.mlet);
        }
        pline("You sense monsters.");
        break;
    }
    case PO_OBJECT_DETECTION: {
        struct obj *o;
        if (fobj == NULL) {
            strange_feeling(obj);
            return 0;
        }
        pline("You sense objects.");
        for (o = fobj; o != NULL; o = o->nobj)
            if ((levl[o->opos].fl & CF_SEEN) == 0)
                set_glyph(o->opos, o->olet);
        break;
    }
    case PO_POISON:
        poisoned("potion");
        if (u_hp < 1)
            killer = "poison potion";
        break;
    case PO_CONFUSION:
        pline("What?  Where am I?");
        start_timer(rn1(7, 16), NULL, 0, "You feel less confused now.", &u_confused);
        break;
    case PO_GAIN_STRENGTH:
        pline("You feel stronger!");
        if (u_str < STR_MAX) {
            u_str++;
            if (u_strmax < u_str)
                u_strmax = u_str;
            setup_you();
        }
        break;
    case PO_SPEED:
        pline("You are moving faster.");
        start_timer(rn1(30, 41), NULL, 0, "You slow down.", &u_fast);
        break;
    case PO_BLINDNESS:
        pline("The world goes dark.");
        make_blind(rn1(200, 400));
        break;
    case PO_GAIN_LEVEL: {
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
        if ((unsigned)u_exp < newexp)
            u_exp = (int)newexp;
        u_tohit++;
        redraw_flags |= REDRAW_HP | REDRAW_HPMAX | REDRAW_LEVEL | REDRAW_EXP;
        u_lev++;
        pline("Welcome to level %d.", u_lev);
        break;
    }
    case PO_EXTRA_HEALING:
        potion_heal(1);
        break;
    default:
        break;
    }

    /* first time this potion type is used: score +10, maybe learn / ask for a name */
    known = &objknown[otyp];
    kb = *known;
    if ((kb & TRIED_POTION) == 0) {
        *known = kb | TRIED_POTION;
        score_add(10);
        if ((kb & ID_POTION) == 0) {
            if (otyp < PO_EXTRA_HIT_POINTS) {         /* its effect is not obvious: offer to name it */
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
 * 4 resurrection (another-chance timer), 5 remove curse, 6 enchant weapon, 7 create monster,
 * 8 damage weapon, 9 rust armor, 10 genocide, 11 light, 12 teleportation, 13 gold detection,
 * 14 identify, 15 magic mapping, 16 fire, 17 charge wand.
 * --------------------------------------------------------------------------------------- */
int doread(struct obj *obj)                        /* EXE f09ba */
{
    int otyp;
    unsigned char *known;
    unsigned char kb;
    int r;

    if (u_blind != 0 || (u_lamps == 0 && (levl[u_pos].fl & CF_LIT) == 0)) {
        pline("It is hard to read in the dark.");
        return 0;
    }
    otyp = obj->otyp;

    switch (otyp) {
    case SC_ENCHANT_ARMOR:
        if (uarm == NULL) {
            strange_feeling(obj);
            return 0;
        }
        pline("Your armor glows purple.");
        if (obj_spe(uarm) < 4) {
            obj_uncurse_plus(uarm);
        } else {
            struct obj *sh = uarms;
            if (sh == NULL || obj_spe(sh) > 2)
                break;
            obj_uncurse_plus(sh);
        }
        u_ac++;
        redraw_flags |= REDRAW_AC;
        break;
    case SC_CONFUSE_MONSTER:
        pline("Your hands start glowing blue.");
        u_confuse_touch += rnd(4);
        break;
    case SC_DESTROY_MONSTERS: {
        struct monst *m, *next;
        for (m = fmon; m != NULL; m = next) {
            next = m->nmon;          /* the EXE reads m->nmon after the kill (freed memory) */
            if (m != shopkeeper)
                delmon(m);
        }
        pline("You hear a distant scream.");
        break;
    }
    case SC_SCARE_MONSTERS: {
        struct monst *m;
        for (m = fmon; m != NULL; m = m->nmon) {
            if (m != shopkeeper && (m->mmode & MMODE_MSTAT_MASK) != MSTAT_FROZ) {
                m->mmode &= BITS_NOT(MMODE_MSTAT_MASK);
                m->mmode |= MSTAT_FLEE;
            }
        }
        pline("You hear a strange warbling noise.");
        break;
    }
    case SC_RESURRECTION:
        pline("This scroll seems blank.");
        start_timer(40, NULL, 0, NULL, &u_another_chance);
        break;
    case SC_REMOVE_CURSE:
        pline("You feel like someone is helping you.");
        if (uleft != NULL)  uleft->ofl &= OF_CLR(OF_CURSED);
        if (uright != NULL) uright->ofl &= OF_CLR(OF_CURSED);
        if (uarm != NULL)   uarm->ofl &= OF_CLR(OF_CURSED);
        if (uwep != NULL)   uwep->ofl &= OF_CLR(OF_CURSED);
        if (uarms != NULL)  uarms->ofl &= OF_CLR(OF_CURSED);
        break;
    case SC_ENCHANT_WEAPON:
        if (uwep == NULL || uwep->olet != ')') {
            strange_feeling(obj);
            return 0;
        }
        weapon_glows("green");
        obj_uncurse_plus(uwep);
        break;
    case SC_CREATE_MONSTER:
        do {
            makemon(NULL);
        } while (fmon->mpos != 0);
        mnexto(fmon);
        break;
    case SC_DAMAGE_WEAPON:
        if (uwep == NULL || uwep->olet != ')') {
            strange_feeling(obj);
            return 0;
        }
        weapon_glows("black");
        obj_enchant_minus(uwep);
        break;
    case SC_RUST_ARMOR:
        if (rust() != 0) {
            strange_feeling(obj);
            return 0;
        }
        break;
    case SC_GENOCIDE: {
        int n = 0;
        int c;
        struct permonst *pm;
        struct monst *m, *next;

        pline("Behold, a scroll of genocide!");
        do {
            pline("What monster (Letter)? ");
            c = ask_key(NULL);
            if (c == KEY_CTRL_A) {              /* ^A: genocide yourself (cheat key in the EXE) */
                u_hp = -1;
                u_another_chance = 0;
                killer = "scroll of genocide";
                return 0;
            }
            /* NOTE: hack.h declares mon[]/mon_extra[] const; they must live in writable memory */
            for (pm = &mon[0][0];
                 pm < &mon[0][0] + 56; pm++) {
                if (pm->mlet == c) {
                    pline("Farewell to all %ss.", pm->mname);
                    pm->mlet = 0;
                    n++;
                }
            }
            if (c == 'B') {                     /* the vampire bat template (DS:2632+2) */
                (&mon_extra[0])->mlet = 0;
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
    case SC_LIGHT:
        litroom();
        break;
    case SC_TELEPORTATION:
        tele();
        break;
    case SC_GOLD_DETECTION: {
        struct gold *g;
        if (gold_piles() == NULL) {
            strange_feeling(obj);
            return 0;
        }
        for (g = gold_piles(); g != NULL; g = g->ngold)
            if ((levl[g->gpos].fl & CF_SEEN) == 0)
                set_glyph(g->gpos, '$');
        pline("You sense gold!");
        break;
    }
    case SC_IDENTIFY: {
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
            if (obj_spe(o) != 0)
                o->ofl |= OF_KNOWN;
            objknown[o->otyp] |= ID_RING;
            break;
        default:
            break;
        }
        prinv(o);
        break;
    }
    case SC_MAGIC_MAPPING: {
        pos_t p;
        struct monst *m;
        pline("You found a map!");
        for (p = 0; p < NCELLS; p++) {
            unsigned char fl = levl[p].fl;
            if ((fl & CF_TYPE) == CT_SDOOR) {
                levl[p].fl = (unsigned char)((fl & BITS_NOT(CF_TYPE)) | CT_DOOR);
                set_glyph(p, G_DOOR);
            } else if ((fl & CF_TYPE) != CT_STONE && (fl & CF_TYPE) < CT_ROOM && (fl & CF_SEEN) == 0) {
                mark_cell_dirty(p);
            }
        }
        if ((levl[xupstair].fl & CF_SEEN) == 0)
            set_glyph(xupstair, '<');
        if (xdnstair != 0 && (levl[xdnstair].fl & CF_SEEN) == 0)
            set_glyph(xdnstair, '>');
        for (m = fmon; m != NULL; m = m->nmon) {
            if ((m->mattr & MATTR_DETECTED) != 0 && (levl[m->mpos].fl & CF_TYPE) != CT_ROOM)
                m->mattr &= BITS_NOT(MATTR_UNSEEN_CELL);
        }
        break;
    }
    case SC_FIRE:
        pline("The scroll erupts in a tower of flame!");
        if (u_fire_cold_res == 0) {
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
    case SC_CHARGE_WAND: {
        struct obj *w;
        pline("You can charge a wand!");
        w = getobj("/", "charge");
        if (w == NULL) {
            pline("Your hair stands on end for a moment.");
        } else {
            int n = rn1(6, 2) + obj_spe(w);
            if (n > 0x1f)
                n = 0x1f;
            set_spe(w, n);
        }
        break;
    }
    default:
        break;
    }

    /* first time this scroll type is read: score +10, maybe learn / ask for a name */
    known = &objknown[obj->otyp];
    kb = *known;
    if ((kb & TRIED_SCROLL) == 0) {
        *known = kb | TRIED_SCROLL;
        score_add(10);
        if ((kb & ID_SCROLL) == 0) {
            if (obj->otyp > SC_DAMAGE_WEAPON)          /* the later scrolls are obvious: identified at once */
                *known |= ID_SCROLL;
            else if (called_scroll[obj->otyp] == NULL)
                docall(obj);
        }
    }
    r = rn2(100);
    if ((unsigned)r > (((unsigned)scroll_prob[obj->otyp] * (unsigned)u_lev) & 0xffff) >> 1) {
        pline("The scroll vanishes!");
        useup(obj);
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1049  'search'
 * --------------------------------------------------------------------------------------- */
int dosearch(struct obj *unused_obj UNUSED)                                 /* EXE f1049 */
{
    for_each_cell(u_pos - (ROWNO + 1), u_pos + (ROWNO + 1), search_cell);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x106c  'wear'   (armor: otyp 0 = shield, otyp 1.. = body armor, AC bonus = otyp + spe)
 * --------------------------------------------------------------------------------------- */
static int in_invent(const struct obj *obj)
{
    const struct obj *o;

    for (o = invent; o != NULL; o = o->nobj)
        if (o == obj)
            return 1;
    return 0;
}

int dowear(struct obj *obj)                        /* EXE f106c */
{
    if (obj->otyp != AR_SHIELD) {
        if (uarm != NULL) {
            pline("You are wearing armor.");
            return 0;
        }
        movemon();
        movemon();
        if (!in_invent(obj))
            return 0;                          /* a robber took it meanwhile (the EXE goes on with the robber's object) */
        multi = -3;
        obj->ofl |= OF_KNOWN;
        u_ac += obj->otyp;
        u_ac += obj_spe(obj);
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
            pline("It's cursed!  You can't.");
            return 0;
        }
        u_ac -= obj_spe(uarms);
    }
    u_ac += obj_spe(obj);
    redraw_flags |= REDRAW_AC;
    obj->ofl |= OF_KNOWN;
    uarms = obj;
    prinv(obj);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1134  unbound key
 * --------------------------------------------------------------------------------------- */
int donocmd(struct obj *unused_obj UNUSED)                                  /* EXE f1134 */
{
    if (last_key < 0x20)
        pline("Unknown command '^%c'", last_key + 0x40);
    else
        pline("Unknown command '%c'", last_key);
    return 0;
}

int doreprint(struct obj *unused_obj UNUSED)                                /* EXE f1163: pline(NULL) repeats the last message */
{
    pline(NULL);
    return 0;
}

#ifndef HACK_RECON_VERSION
#define HACK_RECON_VERSION "unknown"      /* the Makefile and CMakeLists.txt set it from `git describe --tags` */
#endif

int doversion(struct obj *unused_obj UNUSED)                                /* EXE f1170 */
{
    /* The EXE prints only "Hack version 1.21 (Slak was here!)".  The second message names this reconstruction and its release tag;
     * it is separate because pline cuts a message at MSGLEN_MAX (69) characters, as the EXE does, and a git describe string such as
     * "v0.1.0-12-gabc1234-dirty" would not fit after the first.  pline puts it on the same line when it fits. */
    pline("Hack version %d.%02d (Slak was here!)", hack_version_major, hack_version_minor);
#ifndef HACK_TESTHOOKS                    /* the test build prints exactly what the EXE does, so the sessions compare the line */
    pline("hamilton's reconstruction %s", HACK_RECON_VERSION);
#endif
    return 0;
}

int donull(struct obj *unused_obj UNUSED)                                   /* EXE f1186: 'nothing'/'rest' */
{
    return 0;
}

int doscore(struct obj *unused_obj UNUSED)                                  /* EXE f118b */
{
    pline("Your current score is %ld", score_get());
    return 0;
}

/* 0x11a1  'hunger' */
int dohunger(struct obj *unused_obj UNUSED)                                 /* EXE f11a1 */
{
    const char *state = "";

    switch (u_hunger_state) {
    case HS_OK: {
        unsigned idx = (unsigned short)(TIMER_HUNGER.when - moves) / 500u;
        if (idx > 5)
            idx = 5;
        state = hunger_text[idx];
        break;
    }
    case HS_HUNGRY: state = "hungry"; break;
    case HS_WEAK: state = "weak"; break;
    case HS_FAINTING: state = "fainting"; break;
    default:
        break;
    }
    pline("You are %s.", state);
    return 0;
}

int dowieldq(struct obj *unused_obj UNUSED)                                 /* EXE f1216: 'weapon' */
{
    if (uwep == NULL)
        pline("You aren't wielding anything.");
    else
        prinv(uwep);
    return 0;
}

int donumber(struct obj *unused_obj UNUSED)                                 /* EXE f1236: digit typed as a repeat count */
{
    if (multi > COUNT_MAX)
        multi = COUNT_MAX;                     /* the EXE's 16-bit count wraps to a negative one (a long faint) */
    multi = multi * 10 + last_key - 0x2f;
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x1253  'down' / 0x12f9 'up'
 * --------------------------------------------------------------------------------------- */
int dodown(struct obj *unused_obj UNUSED)                                   /* EXE f1253 */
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
        doredraw(NULL);
        return 0;
    }
    pline("You can't go down now.");
    return 0;
}

int dorings(struct obj *unused_obj UNUSED)                                  /* EXE f12be */
{
    if (uleft != NULL)
        prinv(uleft);
    if (uright != NULL)
        prinv(uright);
    if (topl_state != 3)
        pline("You aren't wearing any rings.");
    return 0;
}

int doup(struct obj *unused_obj UNUSED)                                     /* EXE f12f9 */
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
    doredraw(NULL);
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
                pline("It's cursed!  You can't.");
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
            doremove(NULL);
        } else if (obj == uarms) {
            if ((obj->ofl & OF_CURSED) != 0) {
                pline("It's cursed!  You can't.");
            } else {
                u_ac -= obj_spe(obj) + 2;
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
/* Which room's doors a key opens (the EXE's rule).  The six ordinary keys (brass .. copper) open only the doors of a
 * room whose type has the key's number (brass: ROOM_ORDINARY, kryptonite: ROOM_SHOP, iron: ROOM_WALLS, silver:
 * ROOM_LOCK_ENTRY, glass: ROOM_LOCK_EXIT, copper: ROOM_COLORS).  The skeleton key opens any room of an even type and the
 * magic key any room of an odd type. */
static int key_fits_room(const struct obj *key, const struct room *r)
{
    int odd = (r->rtype & 1) != 0;

    if (key->otyp == KY_MAGIC && !odd)
        return 0;
    if (key->otyp == KY_SKELETON && odd)
        return 0;
    return key->otyp > KY_COPPER || r->rtype == key->otyp;
}

static int dolock(struct obj *key)                        /* EXE f14cf */
{
    pos_t door;
    struct room *r;
    unsigned bit;
    int idx;

    if (u_dir == 0) {
        if (getdir(1) == 0)
            return 0;
    }
    door = u_pos + u_dir;
    if (cell_typ(door) != CT_DOOR) {
        pline("There's no door there.");
        return 0;
    }
    r = (u_room == NULL) ? roomat(door) : u_room;
    if (r == NULL) {                               /* GUESS: the EXE dereferences without a check */
        pline("The key doesn't fit.");
        return 0;
    }

    if (key_fits_room(key, r)) {
        /* find the door in the room's door list; locked is the bit mask of locked doors */
        for (idx = 0; idx < ROOM_NDOORS && r->doors[idx] != door; idx++)
            ;
        bit = 1u << (idx & 0x1f);                  /* GUESS: the EXE has no bound on the search */
        if ((bit & (unsigned)r->locked) == 0) {
            r->locked |= (int)bit;
            pline("The door is now %slocked.", "");
        } else {
            r->locked &= ~(int)bit;
            pline("The door is now %slocked.", "un");
        }
        return 0;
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
        pline("It's cursed!  You can't.");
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
            if (c == KEY_ESC)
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
        score_add(10);
    }
    if (otyp < RG_GAIN_STRENGTH || otyp > RG_INCREASE_HIT_POINTS) {
        slot = ring_slot(otyp);
        if (slot != NULL) {
            if (*slot != 0 && *slot != -1)
                timers[*slot].when = 0;
            *slot = -1;
        }
    } else {
        switch (otyp) {
        case RG_GAIN_STRENGTH:                                  /* gain strength */
            u_str += obj_spe(obj);
            u_strmax += obj_spe(obj);
            setup_you();
            break;
        case RG_INCREASE_DAMAGE:                                  /* increase damage */
            u_dmgbonus += obj_spe(obj);
            break;
        case RG_PROTECTION:                                 /* protection */
            u_ac += obj_spe(obj);
            redraw_flags |= REDRAW_AC;
            break;
        case RG_INCREASE_HIT_POINTS: {                               /* increase hit points */
            int v = obj_spe(obj) + u_hp;
            redraw_flags |= REDRAW_HP | REDRAW_HPMAX;
            u_hpmax += obj_spe(obj);
            u_hp = v;
            if (v < 1)
                killer = "cursed ring";
            break;
        }
        default:
            break;
        }
    }
    prinv(obj);
    return 0;
}

int doremove(struct obj *unused_obj UNUSED)                                 /* EXE f17f4: take off the body armor */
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
        if (uarm != a)
            return 0;                          /* a robber took it meanwhile; steal() has already adjusted the armor class */
        u_ac -= a->otyp + obj_spe(a);
        redraw_flags |= REDRAW_AC;
        uarm = NULL;
        prinv_wearing(a);
        return 0;
    }
    pline("It's cursed!  You can't.");
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x186a 'small view', 0x187c 'view'
 * --------------------------------------------------------------------------------------- */
int dosmallview(struct obj *unused_obj UNUSED)                              /* EXE f186a */
{
    dolook(pos_is_you, 0);
    return 0;
}

int doview(struct obj *unused_obj UNUSED)                                   /* EXE f187c */
{
    dolook(pos_in_view, 1);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x18d1  'fight' / 'kill'
 * --------------------------------------------------------------------------------------- */
int dofight(struct obj *unused_obj UNUSED)                                  /* EXE f18d1 */
{
    pos_t target = u_pos + u_dir;
    struct monst *m = mon_at(target);

    if (m == NULL || levl[target].scrsym != m->mdat.mlet) {
        pline("No monster there.");
        multi = 0;
        move_flag = 0;
        return 0;
    }
    fight_target = m;
    if (u_berserk != 0)
        run_mode = RUN_KILL;
    domove(NULL);
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x193e  look at everything satisfying pred (positions); wait != 0: reset the message line after
 * --------------------------------------------------------------------------------------- */
static void dolook(int (*pred)(pos_t), int wait)          /* EXE f193e */
{
    struct trap *tr;
    struct gold *g;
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
    for (tr = ftrap; tr != NULL; tr = tr->ntrap) {
        if (pred(tr->tpos) != 0 && (tr->ttype & TRAP_SEEN) != 0) {
            pline("You see a%s.  (^).", trapname[tr->ttype & TRAP_TYPE_MASK]);
            dodescribe_under(tr->tpos);
            found++;
        }
    }
    for (m = fmon; m != NULL; m = m->nmon) {
        if (pred(m->mpos) != 0 && (u_see_invisible != 0 || (m->mattr & MATTR_INVIS) == 0)) {
            const char *name = m->mdat.mname;
            pline("You see %s %s. (%c)", an(name), name, m->mdat.mlet);
            dodescribe_under(m->mpos);
            found++;
        }
    }
    for (o = fobj; o != NULL; o = o->nobj) {
        if (pred(o->opos) != 0) {
            char *end;
            strcpy(linebuf, "You see ");
            objnam(o, linebuf + 8);
            end = linebuf + strlen(linebuf);
            if (o->olet == '%')
                strcpy(end, "  (%).");
            else
                snprintf(end, sizeof linebuf - (size_t)(end - linebuf), "  (%c).", o->olet);
            pline("%s", linebuf);
            dodescribe_under(o->opos);
            found++;
        }
    }
    for (g = gold_piles(); g != NULL; g = g->ngold) {
        if (pred(g->gpos) != 0) {
            pline("You see %u gold pieces.  ($).", g->amount);
            dodescribe_under(g->gpos);
            found++;
        }
    }
    if (found == 0) {
        pline("You don't see anything.");
    } else if (wait != 0) {
        scr_home();
        scr_clreol();
        topl_end0 = 0;
        topl_end1 = 0;
        topl_state = 0;
    }
}

/* 0x1b82  after a "You see ..." line: park the cursor on the thing and wait */
static void dodescribe_under(pos_t p)                     /* EXE f1b82 */
{
    if (last_key == 'V')
        return;
    if (p == u_pos)
        pline("(Under you)");
    pline_more();
    scr_clreol();
    pos2xy(p);
    scr_gotoxy(cx, cy + 1);
    wait_for_space();
    topl_state = 2;
}

/* 0x1bd6  'describe' (discoveries) */
int dodescribe(struct obj *unused_obj UNUSED)                               /* EXE f1bd6 */
{
    int c;

    pline("Which? (!?/= or space)  ");
    c = ask_key("!?/= ");
    if (c == KEY_ESC)
        return 0;
    if (c == ' ' || c == '!')
        discover_class(18, ID_POTION, potion_name, called_potion, "potion");
    if (c == ' ' || c == '?')
        discover_class(18, ID_SCROLL, scroll_name, called_scroll, "scroll");
    if (c == ' ' || c == '/')
        discover_class(18, ID_WAND, wand_name, called_wand, "wand");
    if (c == ' ' || c == '=')
        discover_class(18, ID_RING, ring_name, called_ring, "ring");
    cornline_end(1);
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
    if (otyp == FD_TRIPE || otyp == FD_LIZARD || rn2(8) == 0) {
        pline(otyp == FD_TRIPE ? "Eych!  Dog food!" : "Blecch!  Rotten food!");
        t = rn2(5);
        if (t == 2) {
            pline("The world spins and goes dark.");
            nomul(-rnd(10));
        } else if (t == 1) {
            pline("Everything suddenly goes dark.");
            make_blind(d(2, 10));
        } else if (t == 0) {
            pline("You feel rather light headed.");
            start_timer(d(2, 4), NULL, 0, "You feel less confused now.", &u_confused);
        }
        add_nutrition(food_nutrition[otyp] / 4);
        return 0;
    }
    if (otyp == FD_RATION) {
        int left = (int)TIMER_HUNGER.when - (int)moves;    /* hunger clock: turns until hungry */
        if (u_hunger_state == HS_OK) {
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
        if (u_hunger_state == HS_OK)
            pline("That %s was delicious!", foodname[otyp]);
        if (otyp == FD_SPINACH) {
            if (rn2(3) != 0) {
                if (u_str == u_strmax)
                    u_strmax++;
                losestr(-1);
            }
        } else if (otyp == FD_STEAK && rn2(2) != 0) {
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
        pline("It's cursed!  You can't.");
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

    if (u_inshop != 0 || (spe = obj_spe(obj)) == 0) {
        pline("Nothing happens.");
        return 0;
    }
    otyp = obj->otyp;
    if (otyp > WA_CREATE_MONSTER && getdir(1) == 0) {    /* the first three wands need no direction */
        move_flag = 0;
        return 0;
    }
    set_spe(obj, spe - 1);
    if ((objknown[otyp] & TRIED_WAND) == 0) {
        objknown[otyp] |= TRIED_WAND;
        score_add(10);
        if (otyp < WA_STRIKING || otyp > WA_MONSTER_INVISIBILITY)    /* the beam wands are not obvious */
            objknown[otyp] |= ID_WAND;
    }
    type = otyp;
    if (type == WA_WONDER)
        type = rn2(NOBJ);
    if (type > WA_DIGGING && type < WA_MAGIC_MISSILE) {   /* the wands that hit the first monster in line */
        tgt = bhit(u_dir, rn1(8, 8), &endpos);
        if (type > WA_STRIKING) {
            pline("Gzap!");
            if (tgt != NULL && tgt->data == &mon_extra[1] && rn2(3) != 0)
                return 0;
        }
        if (tgt == NULL)
            return 0;
    }

    switch (type) {
    case WA_LIGHT:
        litroom();
        break;
    case WA_TRAP_DETECTION:
        if (ftrap == NULL) {
            pline("You have a strange feeling, but it passes.");
        } else {
            struct trap *t;
            for (t = ftrap; t != NULL; t = t->ntrap) {
                t->ttype |= TRAP_SEEN;
                if (levl[t->tpos].scrsym == G_FLOOR || levl[t->tpos].scrsym == G_CORR)
                    set_glyph(t->tpos, '^');
            }
        }
        break;
    case WA_CREATE_MONSTER:
        do {
            makemon(NULL);
        } while (fmon->mpos != 0);
        mnexto(fmon);
        break;
    case WA_WONDER:
        pline("You hear a 'Tweep!'");
        break;
    case WA_DIGGING: {                                      /* digging */
        pos_t p = u_pos;
        int n = rn1(15, 5);
        for (;;) {
            int left = n - 1;
            unsigned char fl;
            if (left == 0 || !(p >= 0 && p < NCELLS - 1))
                break;
            pos2xy(p);
            if (cy == ROWNO - 1 || cx == COLNO - 1)
                break;
            fl = levl[p].fl;
            switch (fl & CF_TYPE) {
            case CT_STONE:
                levl[p].fl = (unsigned char)((fl & BITS_NOT(CF_TYPE)) | CT_CORR);
                set_glyph(p, G_CORR);
                break;
            case CT_CORNER:
                n = 1;
                left = 1;
                break;
            case CT_WALL:
                if (dodoor(p) == p) {
                    levl[p].fl = (unsigned char)((fl & BITS_NOT(CF_TYPE)) | CT_NODOOR);
                    set_glyph(p, G_CORR);
                } else {
                    n = 1;
                    left = 1;
                }
                break;
            case CT_DOOR:
                left = n;                          /* a door: digging through it does not use up strength */
                FALLTHROUGH;
            case CT_SDOOR:
                levl[p].fl = (unsigned char)((fl & BITS_NOT(CF_TYPE)) | CT_NODOOR);
                set_glyph(p, G_CORR);
                break;
            default:                                /* 5, 6, 7: nothing to dig */
                left = n;
                break;
            }
            n = left;
            p += u_dir;
        }
        break;
    }
    case WA_STRIKING:                                        /* striking */
        if (rnd(20) < 20 - tgt->mdat.mdefense) {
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
    case WA_SLOW_MONSTER:                                        /* slow monster */
        tgt->mattr = (tgt->mattr & BITS_NOT(MATTR_SPEED_MASK)) | MSPEED_SLOW;
        break;
    case WA_SPEED_MONSTER:                                        /* speed monster */
        tgt->mattr = (tgt->mattr & BITS_NOT(MATTR_SPEED_MASK)) | MSPEED_FAST;
        break;
    case WA_FRIGHTEN_MONSTER:                                        /* frighten monster */
        tgt->mmode = (tgt->mmode & BITS_NOT(MMODE_MSTAT_MASK)) | MSTAT_FLEE;
        break;
    case WA_CANCELATION:                                        /* cancelation */
        tgt->mattr |= MATTR_CANCELLED;
        break;
    case WA_TELEPORT_MONSTER:                                       /* teleport monster */
        rloc(tgt);
        break;
    case WA_MONSTER_INVISIBILITY:                                       /* monster invisibility */
        tgt->mattr |= MATTR_INVIS;
        if ((levl[tgt->mpos].fl & CF_CANSEE) != 0)
            show_background(tgt->mpos);
        break;
    case WA_POLYMORPH: {                                     /* polymorph */
        int lvl = rn2(8);
        int idx = rn2(7);
        newcham(tgt, &mon[lvl][idx]);
        if (rn2(5) == 0)
            tgt->mattr |= MATTR_CHAM;
        break;
    }
    default: {                                     /* rays */
        int range = rn1(10, 5);
        buzz(type - 0xd, u_pos, u_dir, range + 0x24 - type * 2);
        break;
    }
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x233b  use a magic item/tool (class '"'):
 *   0 sphere of power, 1 mirror, 2 cross, 3 tinderbox, 4 lantern, 5 torch, 6 flask of oil
 * --------------------------------------------------------------------------------------- */

/* call the per-monster attack hook of m */
static void call_gaze_hook(struct monst *m, int when)
{
    mattk_fn_t fn = m->mdat.hook;
    if (fn != NULL) {
        mtmp = m;
        fn(when);
    }
}

static void douse_tool(struct obj *obj)                   /* EXE f233b */
{
    struct obj *o;
    struct monst *m, *next;
    int c;

    switch (obj->otyp) {
    case TL_SPHERE: {                                      /* sphere of power */
        int charges = obj_spe(obj);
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
    case TL_MIRROR:                                        /* mirror */
        for (m = fmon; m != NULL; m = m->nmon) {
            if ((levl[m->mpos].fl & CF_CANSEE) != 0 && (m->mdat.mflags & MF_HOOK_EVENT) != 0 &&
                (m->mattr & MATTR_CANCELLED) == 0) {
                call_gaze_hook(m, 4);
            }
        }
        if (topl_state != 3)
            pline("Nothing happens.");
        return;
    case TL_CROSS:                                        /* cross */
        for (m = fmon; m != NULL; m = m->nmon) {
            if ((levl[m->mpos].fl & CF_CANSEE) != 0 && (m->mdat.mflags & MF_UNDEAD) != 0 &&
                rn2(2) != 0) {
                monnam("%s%s is frightened off.", m);
                m->mmode = (m->mmode & BITS_NOT(MMODE_MSTAT_MASK)) | MSTAT_FLEE;
            }
        }
        if (topl_state != 3)
            pline("Nothing happens.");
        return;
    case TL_LANTERN:
    case TL_TORCH:                                        /* lantern / torch */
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
        if (c == KEY_ESC) {
            move_flag = 0;
            multi = 0;
            return;
        }
        FALLTHROUGH;                               /* light something with it */
    case TL_TINDERBOX:                                        /* tinderbox */
        o = getobj(":", "light");
        if (o == NULL) {
            move_flag = 0;
            multi = 0;
            return;
        }
        if ((o->ofl & OF_UNPAID) != 0) {
            pline("You can't light that");
            return;
        }
        if (o->otyp == TL_OIL || o->otyp == TL_TORCH) {
            if ((o->ofl & OF_QUANMASK) > 1)
                o = splitobj(o);
        } else if (o->otyp != TL_LANTERN) {
            pline("You can't light that");
            return;
        }
        {
            int lit = u_lamps++;
            if (lit == 0)
                vision_on();
        }
        o->ofl |= OF_LIT;
        start_timer(o->otyp == TL_OIL ? rn1(6, 7) : 0x23, lamp_tick, (intptr_t)o, NULL, NULL);
        prinv(o);
        return;
    case TL_OIL:                                        /* flask of oil */
        if ((obj->ofl & OF_LIT) == 0) {
            if ((obj->ofl & OF_UNPAID) != 0) {
                pline("Some magic force prevents you!");
                return;
            }
            o = getobj(";", "fill");
            if (o == NULL) {
                move_flag = 0;
                multi = 0;
            } else {
                set_fuel(o, obj_fuel(o) + LANTERN_MAX);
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
int dohelp(struct obj *unused_obj UNUSED)                                   /* EXE f2668 */
{
    int fd;
    int eof, lines, len = 0, pos = 0, n;
    unsigned char ch = '\n', text[16384];

    fd = port_open_data(HACK_HELPFILE);
    if (fd < 0) {
        pline("Can't open help file!");
        return 0;
    }
    /* the help file is read whole: it may be the original DOS file (CP437 bytes) or UTF-8 text, so it is
     * converted to CP437 first, which is what port_putch expects */
    while (len < (int)sizeof text && (n = port_read(fd, text + len, (unsigned)(sizeof text - (size_t)len))) > 0)
        len += n;
    len = port_text_to_cp437(text, len);
    scr_clear();
    eof = 0;
    lines = 0;
    while (eof == 0) {
        do {
            if (pos < len) {
                ch = text[pos++];
            } else {
                eof++;
                ch = '\n';           /* the EXE would reuse the stale character here */
            }
            port_putch(ch);
        } while (ch != '\n');
        lines++;
        if (lines == SCR_ROWS - 1) {
            int k;
            port_puts("Type q to quit or anything else to continue: ");
            k = port_getkey();
            if (k == 'q')
                break;
            lines = 0;
            scr_clear();
        }
    }
    port_close(fd);
    port_puts("--Type space to continue--");
    wait_for_space();
    doredraw(NULL);
    return 0;
}

/* 0x270a  'get' */
int doget(struct obj *unused_obj UNUSED)                                    /* EXE f270a */
{
    pickup();
    if (topl_state < 2)
        pline("There's nothing here.");
    return 0;
}

int doweight(struct obj *unused_obj UNUSED)                                 /* EXE f2728 */
{
    pline("You are carrying %d (%d max)", u_wtcur, u_wtmax);
    return 0;
}

int doinv(struct obj *unused_obj UNUSED)                                    /* EXE f273e */
{
    if (invent == NULL) {
        pline("You are empty handed.");
        return 0;
    }
    listinv(NULL);
    cornline_end(1);
    return 0;
}

int dounpaid(struct obj *unused_obj UNUSED)                                 /* EXE f2772 */
{
    listinv("$");
    if (corner_lines == 0)
        pline("You have nothing that is unpaid.");
    else
        cornline_end(1);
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
                move_flag = 0;
                return 0;
            }
            n = obj->ofl & OF_QUANMASK;
        } else {
            n = 0;
            for (s = linebuf; *s > '/' && *s < ':'; s++)
                if (n <= COUNT_MAX)                /* already more than a stack holds */
                    n = n * 10 + *s - '0';
            if (n < 1 || (obj->ofl & OF_QUANMASK) < n) {
                pline("You can't drop that many!");
                multi = 0;
                move_flag = 0;
                return 0;
            }
        }
        if (n != (obj->ofl & OF_QUANMASK)) {
            struct obj *part = alloc(sizeof(struct obj));
            *part = *obj;
            obj_add_count(obj, -n);
            part->ofl = (unsigned short)((part->ofl & OF_CLR(OF_QUANMASK)) | n);
            on_list = 0;
            obj = part;
        }
    }
    if (cantdrop(obj) != 0)
        return 0;
    if (on_list)
        unlink_node(obj, &invent);
    strcpy(linebuf, "You dropped ");
    objnam(obj, linebuf + 12);
    pline("%s", linebuf);
    if (u_inshop != 0)
        sellobj(obj);
    wt = obj_weight(obj);
    u_wtcur -= wt;
    if (u_swallowed == 0) {
        char olet = obj->olet;                 /* addobj may merge obj into a stack and free it */
        addobj(obj, &fobj, u_pos);
        if (u_invisible != 0)
            set_glyph(u_pos, olet);
    } else {
        struct obj *loot = (u_stuck)->minvent;
        addobj(obj, &loot, 0);
        (u_stuck)->minvent = loot;
    }
    return 0;
}

/* 0x297e  'options' */
int dooptions(struct obj *unused_obj UNUSED)                                /* EXE f297e */
{
    pline("Set:  ");
    getlin();
    doset1(linebuf);
    return 0;
}

int doarmor(struct obj *unused_obj UNUSED)                                  /* EXE f2998 */
{
    if (uarm != NULL)
        prinv(uarm);
    if (uarms != NULL)
        prinv(uarms);
    if (topl_state != 3)
        pline("You aren't wearing anything.");
    return 0;
}

/* ---------------------------------------------------------------------------------------
 * 0x29d3  lose (n > 0) or gain (n < 0) strength; n == 0 is death by "slow poison"
 * --------------------------------------------------------------------------------------- */
void timer_losestr(intptr_t arg)                   /* timer callback: losestr((int)arg) */
{
    losestr((int)arg);
}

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
static void prinv_wearing(struct obj *obj)                /* EXE f2a15 (was prinv_wearing) */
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
    pline("%s", linebuf);
}
