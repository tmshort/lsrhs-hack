/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.inv.c -- inventory, getobj, map glyph drawing (EXE code 0xbbda..0xd8b5).
 *
 * Contents: getdir, key (re)binding, object naming (objnam), useup, getobj and
 * inventory listing, object generation (mkobj), object weights, discoveries
 * listing, and the map-cell glyph/redraw helpers (set_glyph, newsym, doredraw ...).
 *
 * Conventions used below (see analysis/NOTES_m8.md):
 *  - Positions are pos_t cell indices (levl[p]); the EXE used DS cell addresses.
 *  - struct obj.ofl bit layout as understood from this module:
 *        bits 0..5   = quantity (OBJ_LOW6)
 *        0x40        = lit / burning
 *        0x80        = unpaid
 *        0x100       = "enchantment/charges known"
 *        0x200       = negative-spe marker set by mkobj
 *        bits 8..15  = (tools) charge/fuel byte;  bits 10..15 = signed spe (OBJ_SPE)
 *  - The floor-object list head is fobj (DS:4608) and the gold list head is fgold (DS:4604).
 */
#include "hack.h"
#include "hack.misc.h"
#include "hack.inv.h"
#include "hack.pri.h"
#include "port.h"
#include <stdarg.h>

/* functions used before their definition below */
static void refresh_floor_cb(pos_t p);

/* ------------------------------------------------------------------------------------
 * Object-class data tables (DS images, decoded)
 * ---------------------------------------------------------------------------------- */


/* DS:2d22 potion names (known), DS:2df8 scroll names, DS:2ebc wand names, DS:2fcc ring names */
const char *const potion_name[NOBJ] = {
    "restore strength", "alcohol", "second sight", "forgetfulness", "extra hit points",
    "invisibility", "fruit juice", "healing", "paralysis", "monster detection",
    "object detection", "poison", "confusion", "gain strength", "speed",
    "blindness", "gain level", "extra healing"
};

/* scroll names.  The EXE spells "resurrection" as "ressurection"; it is fixed here on purpose (NOTES_integration.md, item 14). */
const char *const scroll_name[NOBJ] = {
    "enchant armor", "confuse monster", "destroy monsters", "scare monsters", "resurrection",
    "remove curse", "enchant weapon", "create monster", "damage weapon", "rust armor",
    "genocide", "light", "teleportation", "gold detection", "identify",
    "magic mapping", "fire", "charge wand"
};
const char *const wand_name[NOBJ] = {
    "light", "trap detection", "create monster", "wonder", "digging",
    "striking", "slow monster", "speed monster", "frighten monster", "cancelation",
    "teleport monster", "monster invisibility", "polymorph", "magic missile", "fire",
    "sleep", "cold", "death"
};
const char *const ring_name[NOBJ] = {
    "teleportation", "aggravate monster", "hunger", "monster creation", "berserking",
    "regeneration", "searching", "see invisible", "stealth", "another chance",
    "poison resistance", "fire and cold resistance", "protection from magic", "adornment",
    "gain strength", "increase damage", "protection", "increase hit points"
};

/* DS:3092 key materials (',' class), indexed by otyp 0..7 */
static const char *const key_adj[8] = {
    "brass", "kryptonite", "iron", "silver", "glass", "copper", "skeleton", "magic"
};
/* DS:304a tool descriptions (singular, complete sentence), otyp 0..6 */
static const char *const tool_desc[7] = {
    "the sphere of power.", "a mirror.", "a cross.", "a tinderbox.", "a lantern.",
    "a torch.", "a flask of oil."
};
/* DS:3108 weapon names, otyp 0..13 */
static const char *const weapon_name[14] = {
    "arrow", "sling bullet", "crossbow bolt", "dart", "mace", "axe", "flail", "long sword",
    "two handed sword", "dagger", "spear", "bow", "sling", "crossbow"
};
/* DS:2c22 armor names indexed by otyp (otyp 0 is the shield, 1 unused) */
static const char *const armor_name[9] = {
    NULL, NULL, "leather", "ring", "scale", "chain", "splint", "plate", "elfin chain"
};
/* DS:2c4c shield condition names, indexed by low6/10 */
static const char *const shield_cond[4] = { "beat", "battered", "used", "new" };

/* weights: DS:339a tools, DS:33a8 armor, DS:33ba weapons, food (DS:4a7c+6*otyp) */
static const int tool_wt[7]    = { 5, 5, 5, 2, 60, 25, 15 };
static const int armor_wt[9]   = { 50, 0, 150, 250, 400, 300, 400, 450, 100 };
static const int weapon_wt[14] = { 2, 2, 2, 5, 100, 50, 150, 60, 250, 10, 50, 60, 15, 50 };
static const int food_wt[11]   = { 40, 20, 3, 2, 10, 3, 3, 3, 3, 5, 2 };

/* mkobj probability tables (percent per slot, each sums to 100) */
static const int class_prob[10] = { 13, 10, 8, 16, 16, 15, 5, 2, 13, 2 };           /* DS:3410 */
static const char class_chars[10] = { ')', '*', '[', '!', '?', '%', '/', '=', '"', ',' }; /* DS:3424 */
static const unsigned char armor_prob[9]   = { 20, 0, 16, 15, 14, 13, 11, 10, 1 };  /* DS:342e */
static const unsigned char potion_prob[NOBJ] = { 10, 1, 1, 1, 1, 7, 8, 10, 5, 7, 7, 8, 8, 6, 6, 5, 4, 5 }; /* DS:3437 */
const unsigned char scroll_prob[NOBJ] = { 7, 9, 1, 1, 6, 9, 6, 6, 6, 6, 1, 7, 7, 6, 9, 7, 5, 1 };   /* DS:3449 */
static const unsigned char food_prob[11]   = { 50, 20, 3, 5, 5, 3, 3, 3, 3, 3, 2 };  /* DS:345b */
static const unsigned char ring_prob[NOBJ]   = { 6, 7, 7, 8, 2, 2, 5, 9, 5, 8, 2, 3, 2, 6, 7, 7, 7, 7 };   /* DS:3466 */
static const unsigned char key_prob[8]     = { 40, 1, 20, 10, 10, 10, 5, 4 };         /* DS:3478 */

/* ------------------------------------------------------------------------------------
 * ofl bit names
 * ---------------------------------------------------------------------------------- */

/* generic list node: every list in the game starts {next, pos} (EXE f546 walks them) */

/* ------------------------------------------------------------------------------------
 * Small local helpers (EXE library routines)
 * ---------------------------------------------------------------------------------- */

/* ------------------------------------------------------------------------------------
 * getdir  EXE fbbda
 * ---------------------------------------------------------------------------------- */

/* Read a direction key (asking "What direction?" if `prompt` != 0) and return the cell-index
 * delta; also stored in u_dir.  Returns 0 and "Cancelled." for a non-direction key.
 * keymap[k] -> cmdtab entry; a movement key has CW_FIXDIR and its direction in the command word. */
int getdir(int prompt)   /* EXE fbbda */
{
    int c;
    const struct cmd *cmd;

    if (prompt == 0) {
        c = port_getkey();
    } else {
        pline("What direction?");
        c = ask_key(NULL);
    }
    if (c < 0)
        c = ' ';
    else if (c >= KEYMAP_SIZE)
        c = KEYMAP_SIZE - 1;

    cmd = &cmdtab[keymap[c]];
    if ((cmd->flags & CW_FIXDIR) == 0) {
        u_dir = 0;
        pline("Cancelled.");
    } else {
        u_dir = dirs[(cmd->flags & CW_FIXDIR_MASK) >> CW_FIXDIR_SHIFT];
    }
    return u_dir;
}

/* ------------------------------------------------------------------------------------
 * Key binding commands
 * ---------------------------------------------------------------------------------- */

/* 'key' command: bind a command (by name) to a key.  EXE fbc62 */
int dokey(struct obj *unused_obj UNUSED)   /* EXE fbc62 */
{
    int i;
    int c;

    pline("Command:  ");
    getlin();                        /* getlin into linebuf */
    if (linebuf[0] == '\0')
        return 0;
    for (i = 0; i < 74; i++)          /* EXE stops at a NULL-name sentinel after the 74 entries */
        if (strcmp(linebuf, cmdtab[i].name) == 0)
            break;
    if (i == 74) {
        pline("%s isn't a command.", linebuf);
        return 0;
    }
    pline("Key:  ");
    c = ask_key(NULL) & 0xff;
    if (c < 0x80)
        keymap[c] = (unsigned char)i;
    else
        pline("Can't bind to that key!");
    return 0;
}

/* 'savekeys' command: write the 128-entry key map (16-bit command indices) to a file. EXE fbd02 */
int dosavekeys(struct obj *unused_obj UNUSED)   /* EXE fbd02 */
{
    int fd, k;

    pline("Save keys to:  ");
    getlin();
    if (linebuf[0] == '\0')
        return 0;
    fd = port_open(linebuf, 'w');
    if (fd < 0) {
        pline("Can't open %s.", linebuf);
        return 0;
    }
    for (k = 0; k < KEYMAP_SIZE; k++) {
        unsigned char w[2];
        w[0] = keymap[k];             /* index = (cmd entry - 0x286e) / 6, little endian word */
        w[1] = 0;
        port_write(fd, w, 2);
    }
    port_close(fd);
    return 0;
}

/* 'loadkeys' command.  EXE fbd8d */
int doloadkeys(struct obj *unused_obj UNUSED)   /* EXE fbd8d */
{
    pline("Load keys from:  ");
    getlin();
    if (linebuf[0] == '\0')
        return 0;
    loadkeys(linebuf);
    return 0;
}

/* Load a key map file written by dosavekeys.  Also used for the HACK= "keys=" option. EXE fbdb9 */
void loadkeys(const char *name)   /* EXE fbdb9 */
{
    int fd, k;

    fd = port_open(name, 'r');
    if (fd < 0) {
        pline("Can't open %s.", name);
        return;
    }
    for (k = 0; k < KEYMAP_SIZE; k++) {
        unsigned char w[2];
        int idx;
        if (port_read(fd, w, 2) != 2)
            break;                    /* GUESS: EXE would use an uninitialised word here */
        idx = w[0] | (w[1] << 8);
        if (idx < 0 || idx >= 74)
            idx = 0;                  /* GUESS: guard against corrupt files */
        keymap[k] = (unsigned char)idx;
    }
    port_close(fd);
}

/* ------------------------------------------------------------------------------------
 * Object naming
 * ---------------------------------------------------------------------------------- */

/* Format the description of `obj` into `buf` (e.g. "a +1 long sword.", "2 potions of healing.").
 * When the hero cannot see (blind, or not lit) only the generic class name is used.
 * EXE fbe27 */
void objnam(const struct obj *obj, char *buf)   /* EXE fbe27 */
{
    /* callers always pass a spot inside linebuf (or a buffer of at least that size) */
    size_t cap = (buf >= linebuf && buf < linebuf + sizeof linebuf) ? sizeof linebuf - (size_t)(buf - linebuf) : 120;
    int otyp = obj->otyp;
    int low6 = obj->ofl & OF_QUANMASK;           /* quantity */
    int known = (obj->ofl & OF_KNOWN) != 0;
    int spe = obj_spe(obj);
    char sign;
    int unseen;
    const char *a, *c, *d, *e;            /* the EXE's four scratch string slots (bp+0xa,0xc,8,0xe) */

    /* unseen = blind (u_blind) or (no light source u_lamps and cell not lit) */
    if (u_blind != 0)
        unseen = 1;
    else if (u_lamps != 0)
        unseen = 0;
    else
        unseen = (levl[u_pos].fl & CF_LIT) == 0;

    if (spe < 0) {
        spe = -spe;
        sign = '-';
    } else {
        sign = '+';
    }

    switch (obj->olet) {
    case ',':                             /* keys */
        e = "key";
        if (unseen) {
            d = ""; c = ""; a = "a";
        } else {
            d = key_adj[otyp];
            a = an(d);
            c = " ";
        }
        if (low6 > 1)
            snprintf(buf, cap, "%d %s%s%ss.", low6, d, c, e);
        else
            snprintf(buf, cap, "%s %s%s%s.", a, d, c, e);
        break;

    case '"': {                           /* tools / light sources */
        const char *suffix;
        if (low6 > 1) {
            d = (otyp == TL_TORCH) ? "torches" : "flasks of oil";
            snprintf(buf, cap, "%d %s.", low6, d);
        } else {
            strcpy(buf, tool_desc[otyp]);
        }
        if (unseen)
            break;
        if (otyp == TL_LANTERN)
            suffix = "full";
        else if (otyp == TL_TORCH)
            suffix = "left";
        else
            suffix = NULL;
        if (suffix != NULL) {
            int parts = obj_fuel(obj);
            char *end = eos(buf);
            snprintf(end, cap - (size_t)(end - buf), "  (%d part%s %s.)", parts, parts == 1 ? "" : "s", suffix);
        }
        if (obj->ofl & OF_LIT)
            strcat(buf, "  (Lit.)");
        break;
    }

    case '%':                             /* food */
        d = foodname[otyp];
        if (low6 > 1)
            snprintf(buf, cap, "%d %ss.", low6, d);
        else
            snprintf(buf, cap, "%s %s.", an(d), d);
        break;

    case ')':                             /* weapons */
        d = weapon_name[otyp];
        if (known && !unseen) {
            if (low6 > 1)
                snprintf(buf, cap, "%d %c%d %ss.", low6, sign, spe, d);
            else
                snprintf(buf, cap, "a %c%d %s.", sign, spe, d);
        } else if (low6 > 1) {
            snprintf(buf, cap, "%d %ss.", low6, d);
        } else {
            snprintf(buf, cap, "%s %s.", an(d), d);
        }
        break;

    case '[':                             /* armor; otyp 0 is the shield */
        if (otyp == AR_SHIELD) {
            int ci = low6 / 10;
            a = "shield";
            d = shield_cond[ci < 4 ? ci : 3];   /* GUESS: index clamp (EXE reads past the table) */
            if (unseen)
                snprintf(buf, cap, "a %s.", a);
            else if (known)
                snprintf(buf, cap, "a %c%d %s %s.", sign, spe, d, a);
            else
                snprintf(buf, cap, "a %s %s.", d, a);
            if (obj == uarms)
                strcat(buf, "  (Being used.)");
        } else {
            a = "armor";
            d = armor_name[otyp];
            if (known && !unseen)
                snprintf(buf, cap, "%c%d %s %s.", sign, spe, d, a);
            else
                snprintf(buf, cap, "%s %s.", d, a);
            if (obj == uarm)
                strcat(buf, "  (Being worn.)");
        }
        break;

    case '!':                             /* potions */
        a = "potion"; c = "";
        if (unseen) {
            d = ""; e = "";
        } else if (objknown[otyp] & ID_POTION) {
            e = " of ";
            d = potion_name[otyp];
        } else if (called_potion[otyp] != NULL) {
            d = called_potion[otyp];
            e = " called ";
        } else {
            d = ""; e = "";
            a = potion_app_p[otyp];
            c = " potion";
        }
        if (low6 > 1)
            snprintf(buf, cap, "%d %s%ss%s%s.", low6, a, c, e, d);
        else
            snprintf(buf, cap, "%s %s%s%s%s.", an(a), a, c, e, d);
        break;

    case '?':                             /* scrolls */
        if (unseen) {
            e = ""; d = "";
        } else if (objknown[otyp] & ID_SCROLL) {
            d = scroll_name[otyp];
            e = " of ";
        } else if (called_scroll[otyp] != NULL) {
            d = called_scroll[otyp];
            e = " called ";
        } else {
            d = scroll_app_p[otyp];
            e = " labeled ";
        }
        if (low6 > 1)
            snprintf(buf, cap, "%d scrolls%s%s.", low6, e, d);
        else
            snprintf(buf, cap, "a scroll%s%s.", e, d);
        break;

    case '/':                             /* wands */
        a = "wand"; c = "";
        if (unseen) {
            d = ""; e = "";
        } else if (objknown[otyp] & ID_WAND) {
            e = " of ";
            d = wand_name[otyp];
        } else if (called_wand[otyp] != NULL) {
            d = called_wand[otyp];
            e = " called ";
        } else {
            d = ""; e = "";
            a = wand_app_p[otyp];
            c = " wand";
        }
        if (low6 > 1)
            snprintf(buf, cap, "%d %s%ss%s%s.", low6, a, c, e, d);
        else
            snprintf(buf, cap, "%s %s%s%s%s.", an(a), a, c, e, d);
        if (!unseen && known)
            snprintf(eos(buf), cap - strlen(buf), "  (%d charge%s.)", spe, spe == 1 ? "" : "s");
        break;

    case '=':                             /* rings */
        if (unseen) {
            strcpy(buf, "a ring.");
        } else if (objknown[otyp] & ID_RING) {
            d = ring_name[otyp];
            if (known)
                snprintf(buf, cap, "a %c%d ring of %s.", sign, spe, d);
            else
                snprintf(buf, cap, "a ring of %s.", d);
        } else if (called_ring[otyp] != NULL) {
            snprintf(buf, cap, "a ring called %s.", called_ring[otyp]);
        } else {
            d = ring_app_p[otyp];
            snprintf(buf, cap, "%s %s ring.", an(d), d);
        }
        if (obj == uright)
            strcat(buf, "  (On right hand.)");
        if (obj == uleft)
            strcat(buf, "  (On left hand.)");
        break;

    case '*':                             /* gems (colour names shared with potions) */
        e = "gem";
        if (unseen) {
            d = ""; c = ""; a = "a";
        } else {
            d = potion_app_p[otyp];
            a = an(d);
            c = " ";
        }
        if (low6 > 1)
            snprintf(buf, cap, "%d %s%s%ss.", low6, d, c, e);
        else
            snprintf(buf, cap, "%s %s%s%s.", a, d, c, e);
        break;

    default:
        break;
    }

    if (obj == uwep)
        strcat(buf, "  (Weapon in hand.)");
    if (obj->ofl & OF_UNPAID)
        strcat(buf, "  (Unpaid.)");
}

/* ------------------------------------------------------------------------------------
 * Weight / use-up
 * ---------------------------------------------------------------------------------- */

/* Weight of the whole stack (armor ignores the quantity field).  Unknown class: 400. EXE fcba4 */
int obj_weight(const struct obj *obj)   /* EXE fcba4 */
{
    int w;
    switch (obj->olet) {
    case ',': w = 1; break;
    case '"': w = tool_wt[obj->otyp]; break;
    case '[': return armor_wt[obj->otyp];
    case '%': w = food_wt[obj->otyp]; break;
    case '!':
    case '?': w = 25; break;
    case ')': w = weapon_wt[obj->otyp]; break;
    case '=': w = 2; break;
    case '*': w = 3; break;
    case '/': w = 30; break;
    default: return 400;
    }
    return (obj->ofl & OF_QUANMASK) * w;
}

/* Use up one of an inventory object (remove it entirely if it is the last).
 * Unpaid stacks keep a split-off bill entry.  EXE fc5ab */
void useup(struct obj *obj)   /* EXE fc5ab */
{
    unsigned n;
    struct bill *b;
    struct obj *copy;
    struct bill *nb;
    unsigned per;

    u_wtcur -= obj_weight(obj);
    n = obj->ofl & OF_QUANMASK;
    if (n == 1) {
        unlink_node(obj, &invent);
        if (obj == uwep)
            uwep = NULL;
        if ((obj->ofl & OF_UNPAID) == 0)
            free(obj);
        else
            obj->ofl &= OF_CLR(OF_UNPAID);           /* stays alive on the bill list, now paid */
        return;
    }
    n--;
    obj->ofl = (unsigned short)((obj->ofl & OF_CLR(OF_QUANMASK)) | n);
    u_wtcur += obj_weight(obj);
    if ((obj->ofl & OF_UNPAID) == 0)
        return;

    /* unpaid stack: move one item's price from the bill entry to a new "used up" entry */
    for (b = shop_bill; b != NULL && b->obj != obj; b = b->next)
        ;
    if (b == NULL)
        return;                           /* GUESS: EXE would dereference NULL */
    copy = alloc(sizeof(struct obj));
    *copy = *obj;
    copy->ofl = (unsigned short)((copy->ofl & OF_CLR(OF_QUANMASK)) | 1);
    copy->ofl &= OF_CLR(OF_UNPAID);
    per = b->price / (n + 1);
    if (per < 2)
        per = 2;
    if (per < b->price) {
        b->price -= per;
        if (b->price < 2)
            b->price = 3;
    }
    nb = alloc(sizeof(struct bill));
    nb->next = shop_bill;
    nb->obj = copy;
    nb->price = (unsigned short)per;
    shop_bill = nb;
}

/* ------------------------------------------------------------------------------------
 * getobj and inventory display
 * ---------------------------------------------------------------------------------- */

/* Does `obj` qualify for the filter `let`?  `let` is a string of object classes, or a one-char
 * special code ('$' unpaid, ':' fuelable lamp, ';' refillable lantern, '+' worn ring,
 * '-' unworn ring, ']' wearable armor, '(' weapon-or-anything).  NULL accepts everything.
 * `flag` only matters for '(' .  EXE fc971 */
static int obj_matches(const char *let, const struct obj *obj, int flag)   /* EXE fc971 */
{
    if (let == NULL)
        return 1;
    switch (*let) {
    case '$':
        return (obj->ofl & OF_UNPAID) != 0;
    case ':':
        return obj->olet == '"' && (obj->ofl & OF_LIT) == 0 &&
               obj->otyp >= TL_LANTERN && obj->otyp <= TL_OIL &&
               (obj_spe(obj) != 0 || obj->otyp == TL_OIL);
    case ';':
        return obj->olet == '"' && obj->otyp == TL_LANTERN && obj_fuel(obj) <= LANTERN_MAX;
    case '+':
        return obj == uleft || obj == uright;
    case '-':
        return obj->olet == '=' && obj != uleft && obj != uright;
    case ']':
        return obj->olet == '[' && obj != uarms && (obj->otyp == AR_SHIELD || uarm == NULL);
    case '(':
        return flag != 0 || obj->olet == ')';
    default:
        return strchr(let, obj->olet) != NULL;
    }
}

/* Print the inventory line for `obj` ("a - a long sword.").  EXE fcafa */
void prinv(const struct obj *obj)   /* EXE fcafa */
{
    char letter = 'a';
    int cnt = 0;
    const struct obj *o;

    for (o = invent; o != obj; o = o->nobj) {
        letter++;
        if (letter == '{') {
            letter = 'A';
        } else if (letter == '[') {
            letter = 'a';
            cnt++;
        }
    }
    if (cnt == 0)
        snprintf(linebuf, sizeof linebuf, "%c -  ", letter);
    else
        snprintf(linebuf, sizeof linebuf, "%d%c - ", cnt, letter);
    objnam(obj, linebuf + 5);
    pline("%s", linebuf);
}

/* List the inventory objects that match `let` (one cornline per object), followed by the
 * "already used up" unpaid items.  EXE fcc93 */
void listinv(const char *let)   /* EXE fcc93 */
{
    char letter = 'a';
    int cnt = 0;
    struct obj *o;
    struct bill *b;
    unsigned total;

    for (o = invent; o != NULL; o = o->nobj) {
        if (obj_matches(let, o, 0)) {
            if (cnt == 0)
                snprintf(linebuf, sizeof linebuf, "%c -  ", letter);
            else
                snprintf(linebuf, sizeof linebuf, "%d%c - ", cnt, letter);
            objnam(o, linebuf + 5);
            cornline("%s", linebuf);
        }
        if (letter == 'z') {
            letter = 'A';
        } else {
            letter++;
            if (letter == '[') {
                letter = 'a';
                cnt++;
            }
        }
    }

    if (shop_bill == NULL)
        return;
    total = 0;
    for (b = shop_bill; b != NULL; b = b->next) {
        if ((b->obj->ofl & OF_UNPAID) == 0) {
            if (total == 0) {
                cornline("%s", "");
                cornline("Unpaid items already used up:");
            }
            total += b->price;
            snprintf(linebuf, sizeof linebuf, "%u gp for -- ", b->price);
            objnam(b->obj, eos(linebuf));
            cornline("%s", linebuf);
        }
    }
    if (total != 0)
        cornline("Total: %u gp.", total);
}

/* Ask the player for an inventory object.  `let` filters (see obj_matches), `word` is the verb
 * ("drop", "wield" ...).  Returns the object or NULL.  Letters a-z, A-Z; a digit 1-9 prefix
 * selects the (digit*52 + letter)th item; space lists the choices.  EXE fc6fc */
struct obj *getobj(const char *let, const char *word)   /* EXE fc6fc */
{
    struct obj *o;
    int count;
    int shown = 0;                        /* 0 nothing listed, 1 one class listed, 2 full list */
    char tmp[2];
    int ch;

    tmp[0] = tmp[1] = 0;
    count = 0;
    for (o = invent; o != NULL; o = o->nobj)
        if (obj_matches(let, o, 1))
            count++;
    if (invent == NULL || (let != NULL && *let != ')' && count == 0)) {
        pline("You don't have anything to %s.", word);
        return NULL;
    }

    for (;;) {
        for (;;) {
            for (;;) {
                pline("%s what (space for list)?", word);
                ch = ask_key(NULL) & 0xff;
                if (ch == KEY_ESC) {
                    if (shown != 0)
                        cornline_end(0);
                    return NULL;
                }
                if (ch == 0 || strchr("/?!%*)=[\",", ch) == NULL)
                    break;
                /* a class letter: list the inventory objects of that class */
                count = 0;
                for (o = invent; o != NULL; o = o->nobj)
                    if ((unsigned char)o->olet == ch)
                        count++;
                if (count == 0) {
                    pline("You don't have any.");
                } else if ((shown != 2 || let == NULL || strchr(let, ch) == NULL) &&
                           (shown != 1 || tmp[0] != ch)) {
                    tmp[1] = 0;
                    tmp[0] = (char)ch;
                    listinv(tmp);
                    shown = 1;
                }
            }
            if (ch != ' ')
                break;
            if (shown != 2 &&
                (shown != 1 || let == NULL || tmp[0] != *let || let[1] != '\0'))
                listinv(let);
            shown = 2;
        }

        /* an inventory letter (optionally preceded by a digit 1..9) */
        if (ch < '1' || ch > '9') {
            count = 0;
        } else {
            count = (ch - '0') * 52;
            ch = ask_key(NULL) & 0xff;
        }
        if (ch < 'A' || ch > 'Z') {
            if (ch < 'a' || ch > 'z')
                count = 32000;
            else
                count += ch - 'a';
        } else {
            count += ch - 'A' + 26;
        }
        o = invent;
        while (o != NULL && count != 0) {
            o = o->nobj;
            count--;
        }
        if (o != NULL)
            break;
        pline("You don't have that.");
    }

    if (!obj_matches(let, o, 1)) {
        pline("You can't %s that.", word);
        o = NULL;
    }
    if (shown != 0)
        cornline_end(0);
    return o;
}

/* ------------------------------------------------------------------------------------
 * Object generation
 * ---------------------------------------------------------------------------------- */

/* Pick an index from a percent table: r = rn2(100); subtract entries until r < 0.  EXE fd163 */
static int pick_by_prob(const unsigned char *tbl)   /* EXE fd163 */
{
    const unsigned char *p = tbl;
    int r = rn2(100);
    for (r = r - *p; r >= 0; r = r - *p)
        p++;
    return (int)(p - tbl);
}

/* Create a random object of class `cls` (0 = random class) and link it at the head of the
 * floor-object list.  The caller sets opos.  EXE fcdee */
struct obj *mkobj(int cls)   /* EXE fcdee */
{
    struct obj *o;
    int idx, r, t;
    int otyp;

    o = alloc(sizeof(struct obj));
    o->nobj = fobj;
    fobj = o;

    if (cls == 0) {
        idx = 0;
        for (r = rn2(100) - class_prob[idx]; r > 0; r = r - class_prob[idx])
            idx++;
    } else {
        idx = 0;
        while (class_chars[idx] != cls)
            idx++;
    }
    o->olet = class_chars[idx];
    o->ofl = 1;

    switch (idx) {
    case CL_WEAPON:                       /* ')' weapons */
        otyp = rn2(14);
        o->otyp = (unsigned char)otyp;
        if (otyp <= WP_DART)                      /* missiles come in stacks */
            o->ofl = (unsigned short)rn1(6, 6);
        if (rn2(11) == 0) {
            t = rnd(3);
            if (rn2(3) == 0) {
                t = -t;
                o->ofl |= OF_CURSED;
            }
            set_spe(o, t);
        }
        break;
    case CL_GEM:                          /* '*' gems */
        if (rn2(6) == 0)
            o->ofl = 2;
        o->otyp = (unsigned char)rn2(NOBJ);
        break;
    case CL_ARMOR:                        /* '[' armor */
        otyp = pick_by_prob(armor_prob);
        o->otyp = (unsigned char)otyp;
        if (otyp == AR_SHIELD)
            o->ofl = SHIELD_NEW;
        if (rn2(10) == 0) {
            t = rnd(3);
            if (rn2(3) == 0) {
                t = -t;
                o->ofl |= OF_CURSED;
            }
            set_spe(o, t);
        }
        break;
    case CL_POTION:                       /* '!' potions */
        o->otyp = (unsigned char)pick_by_prob(potion_prob);
        break;
    case CL_SCROLL:                       /* '?' scrolls */
        o->otyp = (unsigned char)pick_by_prob(scroll_prob);
        break;
    case CL_FOOD:                         /* '%' food */
        if (rn2(6) == 0)
            o->ofl = 2;
        o->otyp = (unsigned char)pick_by_prob(food_prob);
        break;
    case CL_WAND:                         /* '/' wands */
        o->otyp = (unsigned char)rn2(NOBJ);
        if (rn2(5) == 0)
            t = 0;
        else if (o->otyp <= WA_WONDER)
            t = rn1(12, 20);
        else
            t = rn1(5, 4);
        set_spe(o, t);
        break;
    case CL_RING:                         /* '=' rings */
        otyp = pick_by_prob(ring_prob);
        o->otyp = (unsigned char)otyp;
        t = otyp;
        if (t <= RG_BERSERKING) {
            o->ofl |= OF_CURSED;
        } else if (t > RG_ADORNMENT) {
            if (t == RG_INCREASE_HIT_POINTS)
                t = rn1(7, 6);
            else
                t = rnd(3);
            if (rn2(3) == 0) {
                o->ofl |= OF_CURSED;
                t = -t;
            }
            set_spe(o, t);
        }
        break;
    case CL_TOOL:                         /* '"' tools */
        if (rn2(2) == 0) {
            o->otyp = (unsigned char)rnd(TL_LANTERN);          /* mirror, cross, tinderbox or lantern */
        } else {
            o->ofl = (unsigned short)rn1(6, 2);
            o->otyp = (unsigned char)rn1(2, TL_TORCH);        /* torches or a flask of oil */
            if (o->otyp == TL_TORCH) {
                set_fuel(o, TORCH_FUEL);
            }
        }
        break;
    case CL_KEY:                          /* ',' keys */
        o->otyp = (unsigned char)pick_by_prob(key_prob);
        break;
    default:
        break;
    }
    return o;
}

/* ------------------------------------------------------------------------------------
 * Discoveries listing
 * ---------------------------------------------------------------------------------- */

/* List what the player knows about one object class: identified types ("A potion of healing."),
 * 'called' types ("A potion called X.") or "Nothing about any potions.".  `flagbit` is the
 * identified bit in objknown[] (1 potion, 2 scroll, 4 wand, 8 ring).  EXE fd1b1 */
void discover_class(int n, unsigned flagbit, const char *const *names,
                    char *const *called, const char *label)   /* EXE fd1b1 */
{
    int i;
    int shown = 0;

    cornline("%s", "");
    for (i = 0; i < n; i++) {
        if ((objknown[i] & flagbit) == 0) {
            if (called[i] != NULL) {
                cornline("A %s called %s.", label, called[i]);
                shown++;
            }
        } else {
            cornline("A %s of %s.", label, names[i]);
            shown++;
        }
    }
    if (shown == 0)
        cornline("Nothing about any %ss.", label);
}

/* ------------------------------------------------------------------------------------
 * Screen cell helpers
 * ---------------------------------------------------------------------------------- */

/* Cell flag bits used here (levl[p].fl):
 *   0x07 cell type (0 stone, 1 corner, 2/3 wall, 4 door, 5/6 corridor-ish, 7 room floor)
 *   0x08 glyph is on screen / known     0x10 lit
 *   0x20 seen this turn                 0x40 needs redraw
 *   0x80 remembered-glyph refresh pending */

/* Set the stored glyph of a cell and mark it for redraw.  EXE fd278 */
void set_glyph(pos_t p, int ch)   /* EXE fd278 */
{
    levl[p].scrsym = (unsigned char)ch;
    mark_cell_dirty(p);
}

/* Flag a cell for redraw and grow the dirty rectangle (dirty_lx..34fc x, dirty_ly..3500 y).
 * EXE fd28b */
void mark_cell_dirty(pos_t p)   /* EXE fd28b */
{
    levl[p].fl |= CF_NEW;
    pos2xy(p);
    if (dirty_hx < 0) {
        dirty_lx = cx;
        dirty_hx = cx;
        dirty_ly = cy;
        dirty_hy = cy;
    } else {
        if (cx < dirty_lx)
            dirty_lx = cx;
        else if (dirty_hx < cx)
            dirty_hx = cx;
        if (cy < dirty_ly)
            dirty_ly = cy;
        else if (dirty_hy < cy)
            dirty_hy = cy;
    }
}

/* Draw one map glyph at map position (x,y); screen row is y+1.  EXE fd304 */
void put_map_char(int x, int y, int ch)   /* EXE fd304 */
{
    scr_x = x;
    scr_y = y + 1;
    port_gotoxy(x, y + 1);
    port_putglyph(ch);
    scr_x = scr_x + 1;
}

/* 'redraw' command: repaint the whole map from the remembered glyphs.  EXE fd32b */
int doredraw(struct obj *unused_obj UNUSED)   /* EXE fd32b */
{
    int x, y;

    if (u_swallowed != 0) {
        swallowed_screen();
        return 0;
    }
    scr_clear();                       /* EXE ef39: also resets the message-line state */
    for (y = 0; y < ROWNO; y++) {
        for (x = 0; x < COLNO; x++) {
            struct rm *r = &levl[XY2POS(x, y)];
            if ((r->fl & CF_NEW) == 0) {
                if (r->fl & CF_SEEN)
                    put_map_char(x, y, r->scrsym);
            } else {
                int ch;
                r->fl &= BITS_NOT(CF_NEW);
                ch = r->scrsym;
                put_map_char(x, y, ch);
                if (ch == ' ') {
                    r->fl &= BITS_NOT(CF_SEEN);
                    r->scrsym = (unsigned char)back_to_glyph(XY2POS(x, y));
                } else {
                    r->fl |= CF_SEEN;
                }
            }
        }
    }
    dirty_lx = COLNO;
    dirty_ly = ROWNO;
    redraw_flags = REDRAW_ALL;
    dirty_hx = -1;
    dirty_hy = -1;
    bot();
    return 0;
}

/* Mark the hero's own cell: seen, glyph 0x01 (the hero) unless u_invisible says otherwise,
 * and refresh the surrounding floor when carrying light.  EXE fd41c */
void timer_show_you(intptr_t unused_arg UNUSED)   /* timer callback: show_you() */
{
    show_you();
}

void show_you(void)   /* EXE fd41c */
{
    pos_t p = u_pos;

    levl[p].fl |= CF_CANSEE;
    if (u_invisible == 0 && levl[p].scrsym != 1) {
        set_glyph(p, 1);
    } else if ((levl[u_pos].fl & CF_SEEN) == 0) {
        mark_cell_dirty(p);
    }
    if (u_lamps != 0 && u_blind == 0 &&
        (levl[u_pos].fl & CF_TYPE) != CT_CORR && (levl[u_pos].fl & CF_LIT) == 0) {
        /* DS:3628 holds the address of refresh_floor_cb (DS:3628 = 0xd4a8) */
        for_each_cell(u_pos + DIR_NW, u_pos + DIR_SE, refresh_floor_cb);
    }
}

/* Callback for for_each_cell: a remembered lit-floor glyph (G_FLOOR) that is not displayed gets
 * redrawn.  EXE fd4a8 */
static void refresh_floor_cb(pos_t p)   /* EXE fd4a8 */
{
    if (levl[p].scrsym == G_FLOOR && (levl[p].fl & CF_SEEN) == 0)
        mark_cell_dirty(p);
}

/* The hero can see cell p: update its glyph (monster letter or background) and redraw it if
 * needed.  (EXE "newsym".)  EXE fd4cf */
void newsym(pos_t p)   /* EXE fd4cf */
{
    int typ = (int)cell_typ(p);               /* 0 (stone) for a cell outside the map: west of x = 0, which digging can reach */
    struct monst *m;

    if (typ == CT_STONE || (typ < CT_DOOR && (levl[u_pos].fl & CF_TYPE) == CT_CORR))
        return;
    if (levl[p].fl & CF_CANSEE)
        return;
    if (levl[p].fl & CF_OBJ) {
        show_background(p);
        levl[p].fl &= BITS_NOT(CF_OBJ);
    }
    levl[p].fl |= CF_CANSEE;

    m = find_by_pos(p, fmon);
    if (m != NULL) {
        if (((m->mattr & MATTR_INVIS) == 0 || u_see_invisible != 0) && levl[p].scrsym != m->mdat.mlet)
            set_glyph(p, m->mdat.mlet);
        m->mattr &= BITS_NOT(MATTR_UNSEEN_CELL);
    }
    if ((levl[p].fl & CF_NEW) && levl[p].scrsym == ' ')
        show_background(p);
    if (multi != 0 && (levl[p].fl & CF_LIT) == 0 && levl[p].scrsym == G_FLOOR)
        return;
    if ((levl[p].fl & CF_SEEN) == 0)
        mark_cell_dirty(p);
}

/* The glyph a cell shows when nothing is on it: top object, gold, visible trap, or terrain
 * (box-drawing code-page-437 characters).  EXE fd5eb */
int back_to_glyph(pos_t p)   /* EXE fd5eb */
{
    struct obj *o;
    struct trap *g;
    int typ;

    o = find_by_pos(p, fobj);
    if (o != NULL)
        return (unsigned char)o->olet;
    if (find_by_pos(p, fgold) != NULL)     /* gold list (DS:4604) */
        return '$';
    g = find_by_pos(p, ftrap);
    if (g != NULL && (g->ttype & TRAP_SEEN) != 0)
        return '^';

    typ = levl[p].fl & CF_TYPE;
    switch (typ) {
    case CT_CORNER:
        if (cell_typ(p + DIR_SE) == CT_ROOM)
            return G_TL;
        if (cell_typ(p + DIR_NW) == CT_ROOM)
            return G_BR;
        if (cell_typ(p + DIR_SW) == CT_ROOM)
            return G_TR;
        return G_BL;
    case CT_WALL:
    case CT_SDOOR:
        if (cell_typ(p + DIR_N) == CT_ROOM || cell_typ(p + DIR_S) == CT_ROOM)
            return G_HWALL;
        return G_VWALL;
    case CT_DOOR:
        return G_DOOR;
    case CT_NODOOR:
    case CT_CORR:
        return p == xupstair ? '<' : G_CORR;
    case CT_ROOM:
        if (p == xupstair)
            return '<';
        if (p == xdnstair)
            return '>';
        return G_FLOOR;
    default:
        return ' ';                       /* GUESS: EXE returns an uninitialised value for type 0 */
    }
}

/* Redisplay the background of a cell: floor of an unlit unseen room shows as blank.  EXE fd748 */
void show_background(pos_t p)   /* EXE fd748 */
{
    int g = back_to_glyph(p);
    if (g == G_FLOOR && (levl[p].fl & CF_CANSEE) == 0 && (levl[p].fl & CF_LIT) == 0 && u_blind == 0)
        g = ' ';
    set_glyph(p, g);
}

/* Unless both p and the cell behind the hero (u_pos - direction) are lit, unsee_cell p.  EXE fd791 */
void maybe_unsee(pos_t p)   /* EXE fd791 */
{
    if (p < 0 || p >= NCELLS)
        return;
    if ((levl[p].fl & CF_LIT) == 0 || (cell_fl(u_pos - u_dir) & CF_LIT) == 0)
        unsee_cell(p);
}

/* Flush the dirty rectangle: write every cell flagged 0x40 to the screen.  EXE fd7cb */
void flush_dirty(void)   /* EXE fd7cb */
{
    int x0, x, y;

    if (u_swallowed != 0)
        return;
    x0 = dirty_lx;
    for (y = dirty_ly; y <= dirty_hy; y++) {
        for (x = x0; x <= dirty_hx; x++) {
            struct rm *r = &levl[XY2POS(x, y)];
            if (r->fl & CF_NEW) {
                r->fl &= BITS_NOT(CF_NEW);
                put_map_char(x, y, r->scrsym);
                if (r->scrsym == ' ') {
                    r->fl &= BITS_NOT(CF_CANSEE | CF_SEEN);   /* (the EXE leaves an earlier store of ~CF_CANSEE dead) */
                    r->scrsym = (unsigned char)back_to_glyph(XY2POS(x, y));
                } else {
                    r->fl |= CF_SEEN;
                }
            }
        }
    }
    dirty_lx = COLNO;
    dirty_ly = ROWNO;
    dirty_hx = -1;
    dirty_hy = -1;
}
