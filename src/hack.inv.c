/* hack.inv.c -- module m8 of the HACK.EXE reconstruction (EXE code 0xbbda..0xd8b5).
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
 *  - In the EXE the floor-object list head is DS:4608 and the gold list head is DS:4604;
 *    hack.h has these two names swapped (fobj@4604, fgold@4608).  This file uses the
 *    EXE behaviour: floor objects = (struct obj *)fgold, gold = fobj.
 */
#include "hack.h"
#include "port.h"
#include <stdarg.h>

/* ------------------------------------------------------------------------------------
 * Object-class data tables (DS images, decoded)
 * ---------------------------------------------------------------------------------- */

#define NOBJ 18

/* DS:2d22 potion names (known), DS:2df8 scroll names, DS:2ebc wand names, DS:2fcc ring names */
const char *const potion_name[NOBJ] = {
    "restore strength", "alcohol", "second sight", "forgetfulness", "extra hit points",
    "invisibility", "fruit juice", "healing", "paralysis", "monster detection",
    "object detection", "poison", "confusion", "gain strength", "speed",
    "blindness", "gain level", "extra healing"
};
const char *const scroll_name[NOBJ] = {
    "enchant armor", "confuse monster", "destroy monsters", "scare monsters", "ressurection",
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
    "teleportation", "aggravate monster", "hunger", "monster creation", "berzerking",
    "regeneration", "searching", "see invisible", "stealth", "another chance",
    "poison resistance", "fire and cold resistance", "protection from magic", "adornment",
    "gain strength", "increase damage", "protection", "increase hit points"
};

/* DS:4b50 / 4c6e / 4d10 / 4dc4 : names the player gave with 'call' (NULL = none).
 * DS:4de8: per-otyp "identified" bits: 1 potion, 2 scroll, 4 wand, 8 ring.
 * NEEDS-GLOBAL: declared extern in proto_m8.h, defined here (hack.obj.c/'call' also uses them). */
unsigned char objknown[20];        /* DS:4de8 */

/* DS:3092 key materials (',' class), indexed by otyp 0..7 */
static const char *const key_adj[8] = {
    "brass", "kriptonite", "iron", "silver", "glass", "copper", "skeleton", "magic"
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
static const unsigned char potion_prob[18] = { 10, 1, 1, 1, 1, 7, 8, 10, 5, 7, 7, 8, 8, 6, 6, 5, 4, 5 }; /* DS:3437 */
static const unsigned char scroll_prob[18] = { 7, 9, 1, 1, 6, 9, 6, 6, 6, 6, 1, 7, 7, 6, 9, 7, 5, 1 };   /* DS:3449 */
static const unsigned char food_prob[11]   = { 50, 20, 3, 5, 5, 3, 3, 3, 3, 3, 2 };  /* DS:345b */
static const unsigned char ring_prob[18]   = { 6, 7, 7, 8, 2, 2, 5, 9, 5, 8, 2, 3, 2, 6, 7, 7, 7, 7 };   /* DS:3466 */
static const unsigned char key_prob[8]     = { 40, 1, 20, 10, 10, 10, 5, 4 };         /* DS:3478 */

/* ------------------------------------------------------------------------------------
 * ofl bit names
 * ---------------------------------------------------------------------------------- */
#define OF_LIT      0x40
#define OF_UNPAID   0x80
#define OF_KNOWN    0x100
#define OF_NEG      0x200

#define BILL_HEAD() ((struct bill *)gv_477e)

/* generic list node: every list in the game starts {next, pos} (EXE f546 walks them) */
struct link { struct link *next; pos_t pos; };

/* The EXE's floor-object list (DS:4608) is called fgold in hack.h; see header comment. */
#define floor_objs() (fobj)

/* ------------------------------------------------------------------------------------
 * Small local helpers (EXE library routines)
 * ---------------------------------------------------------------------------------- */

/* EXE f546: walk a {next,pos,...} list until node->pos == p */
static void *find_by_pos(pos_t p, void *head)
{
    struct link *l = head;
    while (l != NULL && l->pos != p)
        l = l->next;
    return l;
}

/* EXE f560: remove `node` from the singly linked list whose head pointer is *head */
static void unlink_node(void *node, void *headp)
{
    struct link **head = headp;
    struct link *l = *head;
    if (l == node) {
        *head = l->next;
        return;
    }
    while (l != NULL && l->next != node)
        l = l->next;
    if (l != NULL)
        l->next = l->next->next;
}

/* EXE m3 an() @4c43: "an" before a vowel, else "a" */
static const char *a_an(const char *s)
{
    return (*s != '\0' && strchr("aeiou", *s) != NULL) ? "an" : "a";
}

/* cell type bits at levl[p].fl & 7, 0 outside the map */
static int cell_typ(pos_t p)
{
    return (p >= 0 && p < NCELLS) ? (levl[p].fl & 7) : 0;
}

/* EXE f e41c (static in hack.pri.c too): apply fn to the cells of the rectangle p1..p2 */
static void for_each_cell(pos_t p1, pos_t p2, void (*fn)(pos_t))
{
    int ncols, i;
    pos_t q;

    if (p2 < p1)
        return;
    ncols = (p2 - p1) / ROWNO + 1;
    do {
        q = p1;
        for (i = 0; i < ncols; i++) {
            if (q >= 0 && q < NCELLS)
                fn(q);
            q += ROWNO;
        }
        p1 += 1;
    } while (q < p2 + ROWNO);
}

/* EXE f e63f (static in hack.pri.c too): a cell is no longer in sight */
static void unsee_cell(pos_t p)
{
    struct monst *m;

    levl[p].fl &= 0xdf;
    m = find_by_pos(p, fmon);
    if (m != NULL && (m->mb4 & 0x40) == 0 && levl[p].scrsym == m->mdat.mlet) {
        show_background(p);
        return;
    }
    if (levl[p].scrsym == 0xb0 && (levl[p].fl & 0x10) == 0 && gv_48a4 == 0) {
        if ((levl[p].fl & 0x40) == 0 || (levl[p].fl & 8) != 0) {
            if (levl[p].fl & 8)
                set_glyph(p, ' ');
        } else {
            levl[p].fl &= 0xbf;
        }
    }
}

/* ------------------------------------------------------------------------------------
 * getdir  EXE fbbda
 * ---------------------------------------------------------------------------------- */

/* Read a direction key (asking "What direction?" if `prompt` != 0) and return the cell-index
 * delta; also stored in gv_48d6.  Returns 0 and "Cancelled." for a non-direction key.
 * keymap[k] -> cmdtab entry; cmd.key bit 3 = "is a direction", low 3 bits = index into dirs[]. */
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
        c = 0x20;
    else if (c > 0x7f)
        c = 0x7f;

    cmd = &cmdtab[keymap[c]];
    if ((cmd->key & 0x08) == 0) {
        gv_48d6 = 0;
        pline("Cancelled.");
    } else {
        gv_48d6 = dirs[cmd->key & 0x07];
    }
    return gv_48d6;
}

/* ------------------------------------------------------------------------------------
 * Key binding commands
 * ---------------------------------------------------------------------------------- */

/* 'key' command: bind a command (by name) to a key.  EXE fbc62 */
int dokey(void)   /* EXE fbc62 */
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
int dosavekeys(void)   /* EXE fbd02 */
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
    for (k = 0; k < 128; k++) {
        unsigned char w[2];
        w[0] = keymap[k];             /* index = (cmd entry - 0x286e) / 6, little endian word */
        w[1] = 0;
        port_write(fd, w, 2);
    }
    port_close(fd);
    return 0;
}

/* 'loadkeys' command.  EXE fbd8d */
int doloadkeys(void)   /* EXE fbd8d */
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
    for (k = 0; k < 128; k++) {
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
    int low6 = obj->ofl & 0x3f;           /* quantity */
    int known = (obj->ofl & OF_KNOWN) != 0;
    int spe = (short)obj->ofl >> 10;
    char sign;
    int unseen;
    const char *a, *c, *d, *e;            /* the EXE's four scratch string slots (bp+0xa,0xc,8,0xe) */

    /* unseen = blind (gv_48a4) or (no light source gv_4884 and cell not lit) */
    if (gv_48a4 != 0)
        unseen = 1;
    else if (gv_4884 != 0)
        unseen = 0;
    else
        unseen = (levl[u_pos].fl & 0x10) == 0;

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
            a = a_an(d);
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
            d = (otyp == 5) ? "torches" : "flasks of oil";
            snprintf(buf, cap, "%d %s.", low6, d);
        } else {
            strcpy(buf, tool_desc[otyp]);
        }
        if (unseen)
            break;
        if (otyp == 4)
            suffix = "full";
        else if (otyp == 5)
            suffix = "left";
        else
            suffix = NULL;
        if (suffix != NULL) {
            int parts = (short)obj->ofl >> 8 & 0xff;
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
            snprintf(buf, cap, "%s %s.", a_an(d), d);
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
            snprintf(buf, cap, "%s %s.", a_an(d), d);
        }
        break;

    case '[':                             /* armor; otyp 0 is the shield */
        if (otyp == 0) {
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
        } else if (objknown[otyp] & 1) {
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
            snprintf(buf, cap, "%s %s%s%s%s.", a_an(a), a, c, e, d);
        break;

    case '?':                             /* scrolls */
        if (unseen) {
            e = ""; d = "";
        } else if (objknown[otyp] & 2) {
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
        } else if (objknown[otyp] & 4) {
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
            snprintf(buf, cap, "%s %s%s%s%s.", a_an(a), a, c, e, d);
        if (!unseen && known)
            snprintf(eos(buf), cap - strlen(buf), "  (%d charge%s.)", spe, spe == 1 ? "" : "s");
        break;

    case '=':                             /* rings */
        if (unseen) {
            strcpy(buf, "a ring.");
        } else if (objknown[otyp] & 8) {
            d = ring_name[otyp];
            if (known)
                snprintf(buf, cap, "a %c%d ring of %s.", sign, spe, d);
            else
                snprintf(buf, cap, "a ring of %s.", d);
        } else if (called_ring[otyp] != NULL) {
            snprintf(buf, cap, "a ring called %s.", called_ring[otyp]);
        } else {
            d = ring_app_p[otyp];
            snprintf(buf, cap, "%s %s ring.", a_an(d), d);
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
            a = a_an(d);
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
    return (int)(obj->ofl & 0x3f) * w;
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
    n = obj->ofl & 0x3f;
    if (n == 1) {
        unlink_node(obj, &invent);
        if (obj == uwep)
            uwep = NULL;
        if ((obj->ofl & OF_UNPAID) == 0)
            free(obj);
        else
            obj->ofl &= 0xff7f;           /* stays alive on the bill list, now paid */
        return;
    }
    n--;
    obj->ofl = (unsigned short)((obj->ofl & 0xffc0) | n);
    u_wtcur += obj_weight(obj);
    if ((obj->ofl & OF_UNPAID) == 0)
        return;

    /* unpaid stack: move one item's price from the bill entry to a new "used up" entry */
    for (b = BILL_HEAD(); b != NULL && b->obj != obj; b = b->next)
        ;
    if (b == NULL)
        return;                           /* GUESS: EXE would dereference NULL */
    copy = alloc(sizeof(struct obj));
    *copy = *obj;
    copy->ofl = (unsigned short)((copy->ofl & 0xffc0) | 1);
    copy->ofl &= 0xff7f;
    per = b->price / (n + 1);
    if (per < 2)
        per = 2;
    if (per < b->price) {
        b->price -= per;
        if (b->price < 2)
            b->price = 3;
    }
    nb = alloc(sizeof(struct bill));
    nb->next = BILL_HEAD();
    nb->obj = copy;
    nb->price = per;
    gv_477e = (struct obj *)nb;
}

/* ------------------------------------------------------------------------------------
 * getobj and inventory display
 * ---------------------------------------------------------------------------------- */

/* Does `obj` qualify for the filter `let`?  `let` is a string of object classes, or a one-char
 * special code ('$' unpaid, ':' fuelable lamp, ';' refillable lantern, '+' worn ring,
 * '-' unworn ring, ']' wearable armor, '(' weapon-or-anything).  NULL accepts everything.
 * `flag` only matters for '(' .  EXE fc971 */
int obj_matches(const char *let, const struct obj *obj, int flag)   /* EXE fc971 */
{
    if (let == NULL)
        return 1;
    switch (*let) {
    case '$':
        return (obj->ofl & OF_UNPAID) != 0;
    case ':':
        return obj->olet == '"' && (obj->ofl & OF_LIT) == 0 &&
               obj->otyp >= 4 && obj->otyp <= 6 &&
               (((short)obj->ofl >> 10) != 0 || obj->otyp == 6);
    case ';':
        return obj->olet == '"' && obj->otyp == 4 && (((short)obj->ofl >> 8) & 0xff) <= 0x32;
    case '+':
        return obj == uleft || obj == uright;
    case '-':
        return obj->olet == '=' && obj != uleft && obj != uright;
    case ']':
        return obj->olet == '[' && obj != uarms && (obj->otyp == 0 || uarm == NULL);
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

    if (gv_477e == NULL)
        return;
    total = 0;
    for (b = BILL_HEAD(); b != NULL; b = b->next) {
        if ((b->obj->ofl & OF_UNPAID) == 0) {
            if (total == 0) {
                cornline("");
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
                if (ch == 0x1b) {
                    if (shown != 0)
                        cornline(NULL, 0);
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
        cornline(NULL, 0);
    return o;
}

/* ------------------------------------------------------------------------------------
 * Object generation
 * ---------------------------------------------------------------------------------- */

/* Pick an index from a percent table: r = rn2(100); subtract entries until r < 0.  EXE fd163 */
int pick_by_prob(const unsigned char *tbl)   /* EXE fd163 */
{
    const unsigned char *p = tbl;
    int r = rn2(100);
    for (r = r - *p; r >= 0; r = r - *p)
        p++;
    return (int)(p - tbl);
}

/* roll "+n/-n" enchantment into ofl: t = value (already negated if cursed) */
static void set_spe(struct obj *o, int t)
{
    o->ofl &= 0x3ff;
    o->ofl |= (unsigned short)((unsigned)t << 10);
}

/* Create a random object of class `cls` (0 = random class) and link it at the head of the
 * floor-object list.  The caller sets opos.  EXE fcdee */
struct obj *mkobj(int cls)   /* EXE fcdee */
{
    struct obj *o;
    int idx, r, t;
    int otyp;

    o = alloc(sizeof(struct obj));
    o->nobj = floor_objs();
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
    case 0:                               /* ')' weapons */
        otyp = rn2(14);
        o->otyp = (unsigned char)otyp;
        if (otyp < 4)
            o->ofl = (unsigned short)rn1(6, 6);
        if (rn2(11) == 0) {
            t = rnd(3);
            if (rn2(3) == 0) {
                t = -t;
                o->ofl |= OF_NEG;
            }
            set_spe(o, t);
        }
        break;
    case 1:                               /* '*' gems */
        if (rn2(6) == 0)
            o->ofl = 2;
        o->otyp = (unsigned char)rn2(18);
        break;
    case 2:                               /* '[' armor */
        otyp = pick_by_prob(armor_prob);
        o->otyp = (unsigned char)otyp;
        if (otyp == 0)
            o->ofl = 0x1e;
        if (rn2(10) == 0) {
            t = rnd(3);
            if (rn2(3) == 0) {
                t = -t;
                o->ofl |= OF_NEG;
            }
            set_spe(o, t);
        }
        break;
    case 3:                               /* '!' potions */
        o->otyp = (unsigned char)pick_by_prob(potion_prob);
        break;
    case 4:                               /* '?' scrolls */
        o->otyp = (unsigned char)pick_by_prob(scroll_prob);
        break;
    case 5:                               /* '%' food */
        if (rn2(6) == 0)
            o->ofl = 2;
        o->otyp = (unsigned char)pick_by_prob(food_prob);
        break;
    case 6:                               /* '/' wands */
        o->otyp = (unsigned char)rn2(18);
        if (rn2(5) == 0)
            t = 0;
        else if (o->otyp < 4)
            t = rn1(12, 20);
        else
            t = rn1(5, 4);
        set_spe(o, t);
        break;
    case 7:                               /* '=' rings */
        otyp = pick_by_prob(ring_prob);
        o->otyp = (unsigned char)otyp;
        t = otyp;
        if (t < 5) {
            o->ofl |= OF_NEG;
        } else if (t > 13) {
            if (t == 0x11)
                t = rn1(7, 6);
            else
                t = rnd(3);
            if (rn2(3) == 0) {
                o->ofl |= OF_NEG;
                t = -t;
            }
            set_spe(o, t);
        }
        break;
    case 8:                               /* '"' tools */
        if (rn2(2) == 0) {
            o->otyp = (unsigned char)rnd(4);
        } else {
            o->ofl = (unsigned short)rn1(6, 2);
            o->otyp = (unsigned char)rn1(2, 5);
            if (o->otyp == 5) {
                o->ofl &= 0xff;
                o->ofl |= 0x1e00;
            }
        }
        break;
    case 9:                               /* ',' keys */
        o->otyp = (unsigned char)pick_by_prob(key_prob);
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
                    const char *const *called, const char *label)   /* EXE fd1b1 */
{
    int i;
    int shown = 0;

    cornline("");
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

/* Flag a cell for redraw and grow the dirty rectangle (gv_34fa..34fc x, gv_34fe..3500 y).
 * EXE fd28b */
void mark_cell_dirty(pos_t p)   /* EXE fd28b */
{
    levl[p].fl |= 0x40;
    pos2xy(p);
    if (gv_34fc < 0) {
        gv_34fa = cx;
        gv_34fc = cx;
        gv_34fe = cy;
        gv_3500 = cy;
    } else {
        if (cx < gv_34fa)
            gv_34fa = cx;
        else if (gv_34fc < cx)
            gv_34fc = cx;
        if (cy < gv_34fe)
            gv_34fe = cy;
        else if (gv_3500 < cy)
            gv_3500 = cy;
    }
}

/* Draw one map glyph at map position (x,y); screen row is y+1.  EXE fd304 */
void put_map_char(int x, int y, int ch)   /* EXE fd304 */
{
    scr_x = x;
    scr_y = y + 1;
    port_gotoxy(x, y + 1);
    port_putch(ch);
    scr_x = scr_x + 1;
}

/* 'redraw' command: repaint the whole map from the remembered glyphs.  EXE fd32b */
int doredraw(void)   /* EXE fd32b */
{
    int x, y;

    if (gv_489c != 0) {
        swallowed_screen();
        return 0;
    }
    scr_clear();                       /* EXE ef39: also resets the message-line state */
    for (y = 0; y < ROWNO; y++) {
        for (x = 0; x < COLNO; x++) {
            struct rm *r = &levl[XY2POS(x, y)];
            if ((r->fl & 0x40) == 0) {
                if (r->fl & 8)
                    put_map_char(x, y, r->scrsym);
            } else {
                int ch;
                r->fl &= 0xbf;
                ch = r->scrsym;
                put_map_char(x, y, ch);
                if (ch == ' ') {
                    r->fl &= 0xf7;
                    r->scrsym = (unsigned char)back_to_glyph(XY2POS(x, y));
                } else {
                    r->fl |= 8;
                }
            }
        }
    }
    gv_34fa = COLNO;
    gv_34fe = ROWNO;
    redraw_flags = 1;
    gv_34fc = -1;
    gv_3500 = -1;
    bot();
    return 0;
}

/* Mark the hero's own cell: seen, glyph 0x01 (the hero) unless gv_48a2 says otherwise,
 * and refresh the surrounding floor when carrying light.  EXE fd41c */
void show_you(void)   /* EXE fd41c */
{
    pos_t p = u_pos;

    levl[p].fl |= 0x20;
    if (gv_48a2 == 0 && levl[p].scrsym != 1) {
        set_glyph(p, 1);
    } else if ((levl[u_pos].fl & 8) == 0) {
        mark_cell_dirty(p);
    }
    if (gv_4884 != 0 && gv_48a4 == 0 &&
        (levl[u_pos].fl & 7) != 6 && (levl[u_pos].fl & 0x10) == 0) {
        /* gv_3628 holds the address of refresh_floor_cb (DS:3628 = 0xd4a8) */
        for_each_cell(u_pos - 24, u_pos + 24, refresh_floor_cb);
    }
}

/* Callback for fn_e41c: a remembered lit-floor glyph (0xb0) that is not displayed gets
 * redrawn.  EXE fd4a8 */
void refresh_floor_cb(pos_t p)   /* EXE fd4a8 */
{
    if (levl[p].scrsym == 0xb0 && (levl[p].fl & 8) == 0)
        mark_cell_dirty(p);
}

/* The hero can see cell p: update its glyph (monster letter or background) and redraw it if
 * needed.  (EXE "newsym".)  EXE fd4cf */
void newsym(pos_t p)   /* EXE fd4cf */
{
    int typ = levl[p].fl & 7;
    struct monst *m;

    if (typ == 0 || (typ < 4 && (levl[u_pos].fl & 7) == 6))
        return;
    if (levl[p].fl & 0x20)
        return;
    if (levl[p].fl & 0x80) {
        show_background(p);
        levl[p].fl &= 0x7f;
    }
    levl[p].fl |= 0x20;

    m = find_by_pos(p, fmon);
    if (m != NULL) {
        if (((m->mb4 & 8) == 0 || gv_48b4 != 0) && levl[p].scrsym != m->mdat.mlet)
            set_glyph(p, m->mdat.mlet);
        m->mb4 &= 0x7f;
    }
    if ((levl[p].fl & 0x40) && levl[p].scrsym == ' ')
        show_background(p);
    if (multi != 0 && (levl[p].fl & 0x10) == 0 && levl[p].scrsym == 0xb0)
        return;
    if ((levl[p].fl & 8) == 0)
        mark_cell_dirty(p);
}

/* The glyph a cell shows when nothing is on it: top object, gold, visible trap, or terrain
 * (box-drawing code-page-437 characters).  EXE fd5eb */
int back_to_glyph(pos_t p)   /* EXE fd5eb */
{
    struct obj *o;
    struct gen *g;
    int typ;

    o = find_by_pos(p, floor_objs());
    if (o != NULL)
        return (unsigned char)o->olet;
    if (find_by_pos(p, (struct obj *)fgold) != NULL)     /* gold list (DS:4604) */
        return '$';
    g = find_by_pos(p, ftrap);
    if (g != NULL && (g->gflag & 0x100) != 0)
        return '^';

    typ = levl[p].fl & 7;
    switch (typ) {
    case 1:
        if (cell_typ(p + 24) == 7)
            return 0xda;
        if (cell_typ(p - 24) == 7)
            return 0xd9;
        if (cell_typ(p - 22) == 7)
            return 0xbf;
        return 0xc0;
    case 2:
    case 3:
        if (cell_typ(p - 1) == 7 || cell_typ(p + 1) == 7)
            return 0xc4;
        return 0xb3;
    case 4:
        return 0xce;
    case 5:
    case 6:
        return p == xupstair ? '<' : 0xb1;
    case 7:
        if (p == xupstair)
            return '<';
        if (p == xdnstair)
            return '>';
        return 0xb0;
    default:
        return ' ';                       /* GUESS: EXE returns an uninitialised value for type 0 */
    }
}

/* Redisplay the background of a cell: floor of an unlit unseen room shows as blank.  EXE fd748 */
void show_background(pos_t p)   /* EXE fd748 */
{
    int g = back_to_glyph(p);
    if (g == 0xb0 && (levl[p].fl & 0x20) == 0 && (levl[p].fl & 0x10) == 0 && gv_48a4 == 0)
        g = ' ';
    set_glyph(p, g);
}

/* Unless both p and the cell behind the hero (u_pos - direction) are lit, fn_e63f p.  EXE fd791 */
void maybe_unsee(pos_t p)   /* EXE fd791 */
{
    if ((levl[p].fl & 0x10) == 0 || (levl[u_pos - gv_48d6].fl & 0x10) == 0)
        unsee_cell(p);
}

/* Flush the dirty rectangle: write every cell flagged 0x40 to the screen.  EXE fd7cb */
void flush_dirty(void)   /* EXE fd7cb */
{
    int x0, x, y;

    if (gv_489c != 0)
        return;
    x0 = gv_34fa;
    for (y = gv_34fe; y <= gv_3500; y++) {
        for (x = x0; x <= gv_34fc; x++) {
            struct rm *r = &levl[XY2POS(x, y)];
            if (r->fl & 0x40) {
                r->fl &= 0xbf;
                put_map_char(x, y, r->scrsym);
                if (r->scrsym == ' ') {
                    r->fl &= 0xd7;        /* clears 0x20 and 0x08 (EXE leaves the earlier 0xdf store dead) */
                    r->scrsym = (unsigned char)back_to_glyph(XY2POS(x, y));
                } else {
                    r->fl |= 8;
                }
            }
        }
    }
    gv_34fa = COLNO;
    gv_34fe = ROWNO;
    gv_34fc = -1;
    gv_3500 = -1;
}
