/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.h -- shared header for the HACK.EXE reconstruction: types, constants, flag bits and the global
 * variables.  The functions of each source file are declared in that file's own header, hack.<file>.h.
 *
 * Original: Lattice C 2.1, 16-bit small model, DS-relative pointers.  This header targets
 * portable C99 (clang/gcc, macOS/Linux/BSD).  Struct sizes differ from the EXE (no packing);
 * the EXE offset of each field is given in comments so decompiled code can be mapped.
 */
#ifndef HACK_H
#define HACK_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "attrs.h"

/* ---- level geometry --------------------------------------------------------------- */
#define COLNO 80
#define ROWNO 23
#define NCELLS (COLNO * ROWNO)
/* Moving one cell is adding a delta to the cell index (a column is ROWNO cells long): */
#define DIR_N   (-1)
#define DIR_S   1
#define DIR_E   ROWNO
#define DIR_W   (-ROWNO)
#define DIR_NE  (ROWNO - 1)
#define DIR_SE  (ROWNO + 1)
#define DIR_SW  (1 - ROWNO)
#define DIR_NW  (-ROWNO - 1)
/* pos_t is an index into levl[]: idx = x*ROWNO + y.  In the EXE a position is the DS
 * address of the 2-byte cell: pos = 0x379e + 2*idx, and pos2xy() recovers x,y.
 * Deltas in dirs[] are in index units (n=-1, ne=+22, e=+23, se=+24, s=+1, sw=-22, w=-23, nw=-24). */
typedef int pos_t;
#define XY2POS(x, y) ((x) * ROWNO + (y))
#define NDIR 8

/* A map cell is two bytes in the EXE: glyph (scrsym) and a flag byte (fl).
 * The low three bits of fl are the cell type, the rest are flags. */
struct rm { unsigned char scrsym; unsigned char fl; };
enum {                       /* cell types: levl[p].fl & CF_TYPE */
    CT_STONE = 0,            /* solid rock / unused */
    CT_CORNER = 1,           /* room wall corner */
    CT_WALL = 2,             /* straight wall segment (only these can become doors) */
    CT_SDOOR = 3,            /* secret door: looks like wall until found */
    CT_DOOR = 4,             /* ordinary door, glyph 0xce */
    CT_NODOOR = 5,           /* doorless doorway, glyph 0xb1 */
    CT_CORR = 6,             /* corridor, glyph 0xb1 */
    CT_ROOM = 7              /* room floor, glyph 0xb0 */
};
#define CF_TYPE   0x07       /* mask for the cell type */
#define CF_SEEN   0x08       /* scrsym is a remembered glyph (the cell has been seen) */
#define CF_LIT    0x10       /* lit */
#define CF_CANSEE 0x20       /* in view right now */
#define CF_NEW    0x40       /* changed since it was drawn: needs a redraw */
#define CF_OBJ    0x80       /* an object or gold lies here (remembered when out of sight) */
#define BITS_NOT(f) ((unsigned char)~(f))   /* mask that clears the bits f of a byte, without a sign conversion: levl[p].fl &= BITS_NOT(CF_SEEN) */

/* Glyphs of the map, as IBM PC code page 437 bytes (port_putch translates them for the terminal). */
#define G_FLOOR    0xb0     /* room floor (shade) */
#define G_CORR     0xb1     /* corridor, doorway */
#define G_VWALL    0xb3
#define G_HWALL    0xc4
#define G_TL       0xda     /* wall corners */
#define G_BL       0xc0
#define G_TR       0xbf
#define G_BR       0xd9
#define G_DOOR     0xce

#define MAXROOM 15
#define ROOM_NDOORS 6        /* most doors a room has */
struct room {            /* array rooms[] (0x18 bytes each in the EXE, DS:460a), nroom of them */
    int lx, hx, ly, hy;  /* the wall rectangle (f7af7 containment test) */
    int doors[ROOM_NDOORS];  /* the door cells, 0-terminated */
    int locked;          /* bit i set: door i is locked (you leave a shop with unpaid goods by door 0 only when it is open) */
    int rtype;           /* ROOM_*: a value < -1 (ROOM_END) terminates the used part (f7af7) */
};

/* A monster's hook or an attack's effect: one function type for both (an effect ignores its argument). */
typedef int (*mattk_fn_t)(int);

/* One entry of a monster's attack list.  The flags say how the entry chains to the next and when its effect runs. */
#define AT_MORE         0x0080   /* another attack follows this one */
#define AT_EFFECT_HIT   0x0100   /* run the effect if this attack hits (it is held until the next effect or the end) */
#define AT_SETHIT       0x0200   /* a hit sets hit_flag |= 1 */
#define AT_CLRHIT       0x0400   /* a hit does hit_flag &= 1 */
#define AT_MORE_IF_HIT  0x0800   /* continue with the next attack only if hit_flag is set */
#define AT_EFFECT_IFHIT 0x1000   /* run the effect if hit_flag is set */
struct attack {
    unsigned char dice, sides;   /* damage d(dice, sides); 0 sides = this monster has no attack */
    unsigned short flags;        /* AT_* */
    mattk_fn_t effect;           /* with AT_EFFECT_*: the attack-effect function; else NULL */
};

/* monster template (mon[level][i]) */
struct permonst {
    const char *mname;   /* +0 */
    unsigned char mlet;  /* +2: display letter; 0 = genocided */
    short mhd;           /* +3: hit dice (0 => rn2-based hp, else d(mhd,8)) */
    unsigned short mspeed;  /* movement points per turn (bat 40, lizard 12): see monster_speed() */
    unsigned short mdefense; /* how hard it is to hit: the hero's to-hit is reduced by it (hit if rnd(20) <= to-hit + 10 - mdefense) */
    const struct attack *attacks;  /* the attack list; the first entry's sides are 0 if it has none */
    mattk_fn_t hook;     /* the monster's special function, or NULL; mflags MF_HOOK_* say when it is called */
    unsigned short mflags; /* +12: bit 0x10 => call attk fn with arg 2 after creation (makemon) */
    short mexp;          /* experience points for killing it (MON_EXP) */
};

struct monst {           /* 0x20 bytes, alloc(0x20) in makemon */
    struct monst *nmon;  /* +0 */
    pos_t mpos;          /* +2 */
    unsigned char mattr; /* attributes: speed class, hidden, invisible, shape changer, cancelled ... (MATTR_*; zeroed by makemon) */
    unsigned char mmode; /* state (MSTAT_*) and peaceful field (MMODE_*) */
    struct permonst mdat;        /* +6..+0x15: private copy of template */
    const struct permonst *data; /* +0x16: original template pointer */
    int mhp;             /* +0x18 */
    int orig_hp;         /* +0x1a */
    int mgold;           /* gold carried (pickpocket etc.) / a shopkeeper's cash */
    struct obj *minvent; /* +0x1e: objects the monster carries (stolen/amulet), was int mw1e */
};

/* ---- flag bits shared by all modules --------------------------------------------------------- */

/* monst.mattr (+4).  The low two bits are the speed class (the original Hack's mspeed). */
#define MATTR_SPEED_MASK 0x03
#define MSPEED_NORMAL  0        /* normal speed */
#define MSPEED_CONF    1        /* confused: wanders at random */
#define MSPEED_SLOW    2        /* slow: moves on odd turns only */
#define MSPEED_FAST    3        /* fast: moves twice */
#define MATTR_SINV       0x04     /* hidden / inert: dochug returns at once (the original's sinv) */
#define MATTR_INVIS      0x08     /* invisible (seen only with see invisible) */
#define MATTR_CHAM       0x10     /* shape changer (chameleon, vampire): changes shape 1 turn in 6 */
#define MATTR_CANCELLED  0x20     /* cancelled: no special abilities */
#define MATTR_DETECTED    0x40     /* shown by monster detection (the potion): its glyph is drawn wherever it is, in sight or not */
#define MATTR_UNSEEN_CELL 0x80     /* a detected monster's glyph is on a cell you have not seen: when it leaves, the cell is blanked, not redrawn */

/* monst.mmode (+5) */
#define MMODE_MSTAT_MASK 0x03     /* monster state: */
#define MSTAT_NORMAL   0
#define MSTAT_FLEE     1        /* fleeing */
#define MSTAT_SLEEP    2        /* asleep / busy */
#define MSTAT_FROZ     3        /* frozen / helpless */
#define MMODE_PEACE_MASK 0x0c     /* the peaceful field: 0 = hostile; nonzero = does not attack, and "gets angry" when hit (only a shopkeeper's 2, MMODE_CALM, is ever set) */
#define MMODE_PEACE_SHIFT 2
#define MMODE_CALM       0x08     /* the peace field set to 2: calm */

/* permonst.mflags (monster template +12) */
#define MF_ITEMLIKE     0x0003  /* mask: what kind of thrown object it likes to catch: */
#define MF_LIKES_NOTHING 0x0000 /*   nothing (the other values below) */
#define MF_LIKES_FOOD   0x0001  /*   food ('%') */
#define MF_LIKES_MAGIC  0x0002  /*   potions, scrolls, gems, rings and wands ("!?*=/") */
#define MF_LIKES_ARMOR  0x0003  /*   armour ('[', except type 2) */
#define MF_HOOK_TURN    0x0004  /* special function called with 0 every turn (unless cancelled) */
#define MF_HOOK_BUMP    0x0008  /* special function called with 1 when you bump or hit it */
#define MF_HOOK_CREATE  0x0010  /* special function called with 2 when it is created (and 0 after it changes shape) */
#define MF_HOOK_SWALLOW 0x0020  /* special function called with 3 while it holds you (instead of digesting) */
#define MF_HOOK_EVENT   0x0040  /* special function called with 4 for broadcast events (a mirror: evil eye, cockatrice) */
#define MF_HOOK_GOAL    0x0080  /* special function called with 5 returns the monster's movement goal */
#define MF_REGEN        0x0100  /* regenerates 1 hp every turn */
#define MF_REGEN2       0x0200  /* regenerates 2 more hp every turn */
#define MF_COLD_LIGHT   0x0400  /* takes 3d6 from a cold ray (adds to MF_COLD_HEAVY; neither bit = immune to cold) */
#define MF_COLD_HEAVY   0x0800  /* takes 6d6 from a cold ray */
#define MF_FIRE_LIGHT   0x1000  /* takes 3d6 from a fire ray, d8 from burning oil, 4d8 from an exploding room (adds to MF_FIRE_HEAVY; neither = immune to fire) */
#define MF_FIRE_HEAVY   0x2000  /* takes 6d6 from a fire ray, 2d8 from burning oil, 8d8 from an exploding room */
#define MF_LARGE        0x4000  /* large monster: weapons do their weapon_dmg_large damage */
#define MF_UNDEAD       0x8000  /* undead (zombie, ghost, wraith, vampire, vampire bat): a cross frightens it; immune to sleep and death rays */

/* obj.ofl: low 6 bits = quantity, bits 10..15 = enchantment (see obj_spe) */
#define OF_QUANMASK 0x3f
#define OF_LIT      0x40        /* burning */
#define OF_UNPAID   0x80        /* on the shop bill / shop property */
#define OF_KNOWN    0x100       /* enchantment / charges known */
#define OF_CURSED   0x200       /* cursed (the generator also gives cursed objects a negative enchantment) */
#define OF_CLR(f)   ((unsigned short)~(f))   /* mask that clears the bits f of ofl */
#define OF_NOSPE    0x03ff      /* everything except the enchantment field */
#define OF_NOFUEL   0x00ff      /* everything except the fuel byte of a lamp */
/* A lamp, torch or flask of oil keeps its fuel in the high byte of ofl, where other objects have the known and cursed
 * bits and the enchantment. */
#define FUEL_SHIFT  8
#define TORCH_FUEL  30          /* a new torch (a flask of oil starts with 0 and is poured into a lantern) */
#define SHIELD_NEW  30          /* a new shield: its quantity field holds the condition * 10 (see shield_cond) */
#define LANTERN_MAX 50          /* a lantern takes oil while it holds no more than this; a flask adds this much */

enum {                       /* object classes, in the order of class_chars[] (mkobj) */
    CL_WEAPON, CL_GEM, CL_ARMOR, CL_POTION, CL_SCROLL, CL_FOOD, CL_WAND, CL_RING, CL_TOOL, CL_KEY
};
/* ---- object types: obj.otyp is an index into the class's tables (see objnam in hack.inv.c) ---- */
enum {                       /* potions (olet '!'): index of potion_name[] */
    PO_RESTORE_STRENGTH = 0,
    PO_ALCOHOL = 1,
    PO_SECOND_SIGHT = 2,
    PO_FORGETFULNESS = 3,
    PO_EXTRA_HIT_POINTS = 4,
    PO_INVISIBILITY = 5,
    PO_FRUIT_JUICE = 6,
    PO_HEALING = 7,
    PO_PARALYSIS = 8,
    PO_MONSTER_DETECTION = 9,
    PO_OBJECT_DETECTION = 10,
    PO_POISON = 11,
    PO_CONFUSION = 12,
    PO_GAIN_STRENGTH = 13,
    PO_SPEED = 14,
    PO_BLINDNESS = 15,
    PO_GAIN_LEVEL = 16,
    PO_EXTRA_HEALING = 17,
};
enum {                       /* scrolls (olet '?'): index of scroll_name[] */
    SC_ENCHANT_ARMOR = 0,
    SC_CONFUSE_MONSTER = 1,
    SC_DESTROY_MONSTERS = 2,
    SC_SCARE_MONSTERS = 3,
    SC_RESURRECTION = 4,
    SC_REMOVE_CURSE = 5,
    SC_ENCHANT_WEAPON = 6,
    SC_CREATE_MONSTER = 7,
    SC_DAMAGE_WEAPON = 8,
    SC_RUST_ARMOR = 9,
    SC_GENOCIDE = 10,
    SC_LIGHT = 11,
    SC_TELEPORTATION = 12,
    SC_GOLD_DETECTION = 13,
    SC_IDENTIFY = 14,
    SC_MAGIC_MAPPING = 15,
    SC_FIRE = 16,
    SC_CHARGE_WAND = 17,
};
enum {                       /* wands (olet '/'): index of wand_name[] */
    WA_LIGHT = 0,
    WA_TRAP_DETECTION = 1,
    WA_CREATE_MONSTER = 2,
    WA_WONDER = 3,
    WA_DIGGING = 4,
    WA_STRIKING = 5,
    WA_SLOW_MONSTER = 6,
    WA_SPEED_MONSTER = 7,
    WA_FRIGHTEN_MONSTER = 8,
    WA_CANCELATION = 9,
    WA_TELEPORT_MONSTER = 10,
    WA_MONSTER_INVISIBILITY = 11,
    WA_POLYMORPH = 12,
    WA_MAGIC_MISSILE = 13,
    WA_FIRE = 14,
    WA_SLEEP = 15,
    WA_COLD = 16,
    WA_DEATH = 17,
};
enum {                       /* rings (olet '='): index of ring_name[] */
    RG_TELEPORTATION = 0,
    RG_AGGRAVATE_MONSTER = 1,
    RG_HUNGER = 2,
    RG_MONSTER_CREATION = 3,
    RG_BERSERKING = 4,
    RG_REGENERATION = 5,
    RG_SEARCHING = 6,
    RG_SEE_INVISIBLE = 7,
    RG_STEALTH = 8,
    RG_ANOTHER_CHANCE = 9,
    RG_POISON_RESISTANCE = 10,
    RG_FIRE_AND_COLD_RESISTANCE = 11,
    RG_PROTECTION_FROM_MAGIC = 12,
    RG_ADORNMENT = 13,
    RG_GAIN_STRENGTH = 14,
    RG_INCREASE_DAMAGE = 15,
    RG_PROTECTION = 16,
    RG_INCREASE_HIT_POINTS = 17,
};
enum {                       /* weapons (olet ')') */
    WP_ARROW = 0,
    WP_SLING_BULLET = 1,
    WP_CROSSBOW_BOLT = 2,
    WP_DART = 3,
    WP_MACE = 4,
    WP_AXE = 5,
    WP_FLAIL = 6,
    WP_LONG_SWORD = 7,
    WP_TWO_HANDED_SWORD = 8,
    WP_DAGGER = 9,
    WP_SPEAR = 10,
    WP_BOW = 11,
    WP_SLING = 12,
    WP_CROSSBOW = 13,
};
enum {                       /* armor (olet '['); otyp + enchantment is the armour class bonus */
    AR_SHIELD = 0,
    AR_UNUSED = 1,
    AR_LEATHER = 2,
    AR_RING = 3,
    AR_SCALE = 4,
    AR_CHAIN = 5,
    AR_SPLINT = 6,
    AR_PLATE = 7,
    AR_ELFIN_CHAIN = 8,
};
enum {                       /* tools (olet '"') */
    TL_SPHERE = 0,
    TL_MIRROR = 1,
    TL_CROSS = 2,
    TL_TINDERBOX = 3,
    TL_LANTERN = 4,
    TL_TORCH = 5,
    TL_OIL = 6,
};
enum {                       /* food (olet '%'): index of foodname[] */
    FD_RATION = 0,
    FD_TRIPE = 1,
    FD_JERKY = 2,
    FD_LIZARD = 3,
    FD_STEAK = 4,
    FD_ORANGE = 5,
    FD_APPLE = 6,
    FD_PEAR = 7,
    FD_BANANA = 8,
    FD_SPINACH = 9,
    FD_EGG = 10,
};
enum {                       /* keys (olet ','): the material */
    KY_BRASS = 0,
    KY_KRYPTONITE = 1,
    KY_IRON = 2,
    KY_SILVER = 3,
    KY_GLASS = 4,
    KY_COPPER = 5,
    KY_SKELETON = 6,
    KY_MAGIC = 7,
};

/* objknown[otyp]: low nibble = identified (by class), high nibble = tried */
#define ID_POTION    0x01
#define ID_SCROLL    0x02
#define ID_WAND      0x04
#define ID_RING      0x08
#define TRIED_POTION 0x10
#define TRIED_SCROLL 0x20
#define TRIED_WAND   0x40
#define TRIED_RING   0x80

/* redraw_flags: which parts of the status line bot() redraws */
#define REDRAW_ALL    0x001
#define REDRAW_GOLD   0x002
#define REDRAW_HP     0x004
#define REDRAW_HPMAX  0x008
#define REDRAW_STR    0x010
#define REDRAW_AC     0x020
#define REDRAW_LEVEL  0x040
#define REDRAW_EXP    0x080
#define REDRAW_HUNGER 0x100

/* Traps and gold piles are lists that start {next, pos} like the object and monster lists (find_by_pos and
 * unlink_node work on that common prefix). */
struct trap {
    struct trap *ntrap;
    pos_t tpos;
    unsigned ttype;      /* the trap type (TR_*), with TRAP_SEEN set once you have found it */
};
struct gold {
    struct gold *ngold;
    pos_t gpos;
    unsigned amount;     /* gold pieces in the pile */
};

/* The lists of objects, monsters, gold and traps all start {next, pos}; the EXE's two list routines work on
 * that common prefix: f546 (find the node at a position) and f560 (unlink a node). */
struct link { struct link *next; pos_t pos; };
void *find_by_pos(pos_t p, void *list);       /* EXE f546: first node of `list` whose pos == p, or NULL */
int unlink_node(void *node, void *headp);     /* EXE f560: remove node from the list *headp; 0 if found */

struct obj {
    struct obj *nobj;    /* +0 */
    pos_t opos;          /* +2 */
    char olet;           /* +4: class char ( ) [ ! ? / = * , " % etc. */
    unsigned char otyp;  /* +5 */
    unsigned short ofl;  /* +6: bitfield word. Lattice allocates bitfields MSB first, so
                          * (ofl >> 10) = first-declared 6-bit field (spe/enchant), low 6 bits are
                          * a separate field used as merge count; bits 0x80/0x40 are 'pending' flags */
};
#define OBJ_SPE(o)   ((o)->ofl >> 10)
/* Enchantment / charges: the signed 6-bit field in bits 10..15 of ofl. */
#define OBJ_SPE_SHIFT 10
static inline int obj_spe(const struct obj *o) { return ((short)o->ofl) >> OBJ_SPE_SHIFT; }
static inline void set_spe(struct obj *o, int v)
{
    o->ofl = (unsigned short)((o->ofl & 0x3ff) | (((unsigned)v & 0x3f) << OBJ_SPE_SHIFT));
}
#define OBJ_LOW6(o)  ((o)->ofl & OF_QUANMASK)
static inline int obj_fuel(const struct obj *o) { return (o->ofl >> FUEL_SHIFT) & 0xff; }
static inline void set_fuel(struct obj *o, int v)
{
    o->ofl = (unsigned short)((o->ofl & OF_NOFUEL) | ((unsigned)v << FUEL_SHIFT));
}

/* Function-pointer types.  The EXE stores near code pointers in tables (commands, timers, monster hooks); here each
 * table holds one exact type, so a call never goes through a cast.  Every function in a table has that signature. */
typedef void (*cellfn)(pos_t);   /* per-cell callback (for_each_cell, prl1) */
typedef void (*timer_fn_t)(intptr_t);   /* timer callback: one int-or-pointer argument, so every callback has this exact type */
typedef int (*cmdfn_t)(struct obj *);             /* command handler: every one takes an object (NULL if unused) and returns an int */
struct obj;
struct timer {           /* 10 bytes at DS:4780 + 10*i; main_loop scans for when == moves */
    unsigned when;       /* turn on which it fires (0 = unused) */
    timer_fn_t fn;       /* callback, called with arg (a small int or an object pointer) */
    intptr_t arg;
    const char *msg;     /* printed (pline) after the callback */
    int *flagp;          /* cleared when it fires */
};
#define NTIMER 20
#define TIMER_HUNGER (timers[0])    /* DS:4780: next hunger step (starts at turn 1000) */
#define TIMER_REGEN  (timers[1])    /* DS:478a: next hit point regeneration */

/* Command words: what a command does before it runs (rhack decodes them). */
#define CW_CLASS_MASK   0x000f   /* with CW_ASKOBJ: the objects getobj offers (a GO_* index into getobj_classes) */
#define CW_CLASS(c)     (c)
#define CW_RUN_MASK     0x0070   /* the run mode (RUN_*) shifted up by CW_RUN_SHIFT */
#define CW_RUN_SHIFT    4
#define CW_RUN(m)       ((m) << CW_RUN_SHIFT)
#define CW_DIRPROMPT    0x0080   /* passed to getdir: ask for the direction with a prompt */
#define CW_FIXDIR_MASK  0x0700   /* with CW_FIXDIR: the direction, a DIDX_* index into dirs[], shifted up */
#define CW_FIXDIR_SHIFT 8
#define CW_FIXDIR       0x0800   /* a fixed direction (the movement keys) */
#define CW_DIR(d)       (CW_FIXDIR | ((d) << CW_FIXDIR_SHIFT))
#define CW_ASKDIR       0x1000   /* ask for a direction */
#define CW_ASKOBJ       0x2000   /* ask for an object */
#define CW_KEEPCOUNT    0x4000   /* keep the repeat count (multi) */
#define CW_TURN         0x8000   /* the command takes a turn (move_flag) */
enum { GO_ANY, GO_PUTON, GO_TAKEOFF, GO_WEAR, GO_FOOD, GO_POTION, GO_SCROLL, GO_WEAPON, GO_WAND, GO_CALL };   /* getobj_classes[] */
enum { RUN_NONE, RUN_MOVE, RUN_RUN, RUN_WALK, RUN_FIGHT, RUN_KILL };   /* run_mode: how the hero is moving */
enum { DIDX_N, DIDX_NE, DIDX_E, DIDX_SE, DIDX_S, DIDX_SW, DIDX_W, DIDX_NW };   /* index into dirs[] */
struct cmd {             /* keymap[] maps a key to an entry of cmdtab[] */
    const char *name;
    unsigned short flags;    /* CW_*: what to ask for and whether it takes a turn */
    cmdfn_t fn;          /* the handler; gets the chosen object, or NULL if the command takes none */
};
extern struct cmd cmdtab[74];
#define KEYMAP_SIZE 128
extern unsigned char keymap[KEYMAP_SIZE];

/* ---- globals (see analysis/names.tsv: offsets, evidence, confidence) ----------------- */
extern const char * plname;  /* DS:1058 M player name pointer; default DS:0e2f 'J. Random Hacker'; set by name= option (f5012, f4871) */
extern int room_free_area;  /* DS:166a floor area of the room being stocked (mklev) */
extern int mkobj_class;  /* DS:1748 object class for mkobj() when generating a pile */
extern struct monst * mtmp;  /* DS:1770 M current monster (90+ refs; saved/restored around makemon init call) */
extern int hit_count;  /* DS:1772 attacks that hit in this round of combat */
extern unsigned hit_flag;  /* DS:1774 something was hit this round */
extern struct monst * fight_target;  /* DS:1c56 monster picked by the fight command (read by domove) */
extern int topl_col;  /* DS:34ca column after the last message on the top line */
extern int dirty_lx;  /* DS:34fa dirty rectangle: low x (cells to redraw) */
extern int dirty_hx;  /* DS:34fc dirty rectangle: high x (-1 = nothing dirty) */
extern int dirty_ly;  /* DS:34fe dirty rectangle: low y */
extern int dirty_hy;  /* DS:3500 dirty rectangle: high y */
extern struct rm levl[NCELLS];  /* DS:379e H 80x23 cells x 2 bytes (DS:379e..45fe); pos = cell pointer */

/* Bounds-safe reads of a map cell's flag byte, glyph and type bits (0 outside the map; the EXE would read whatever
 * lay next to levl[] in its data segment). */
static inline unsigned cell_fl(pos_t p) { return (p >= 0 && p < NCELLS) ? levl[p].fl : 0; }
static inline unsigned cell_ch(pos_t p) { return (p >= 0 && p < NCELLS) ? levl[p].scrsym : 0; }
static inline int cell_typ(pos_t p) { return (int)(cell_fl(p) & 7); }

extern pos_t xupstair;  /* DS:45fe H up staircase cell; u.pos starts here (main_loop); 'up' cmd compares */
extern pos_t xdnstair;  /* DS:4600 H down staircase cell; 'down' cmd compares */
extern struct monst * fmon;  /* DS:4602 H monster list head */
extern struct gold * fgold;  /* DS:4604 gold pile list head (6-byte nodes: next,pos,amount at +4) */
extern struct trap * ftrap;  /* DS:4606 M trap list head (look: names via trapname[]) */
extern struct obj * fobj;  /* DS:4608 floor object list head (addobj merges here) */
extern struct room rooms[MAXROOM];  /* DS:460a H 15 rooms x 0x18 bytes (written to level file with 0x168 bytes) */
extern int shop_markup;  /* DS:4772 price surcharge accumulated while shopping; -1 = you robbed the shop */
extern struct room * shop_room;  /* DS:4774 room of the current shop (NULL if none) */
extern struct monst * shopkeeper;  /* DS:4776 shopkeeper of the current shop */
extern pos_t shop_door;  /* DS:4778 the shop's door cell */
extern const char * shk_name;  /* DS:477a M 'Welcome to %s's %s.' arg1 = shopkeeper name */
extern const char * shk_type;  /* DS:477c M 'Welcome to %s's %s.' arg2 = shop type name */
/* shop bill entry (shop_bill list): 3 words in the EXE (alloc(6)) */
struct bill {
    struct bill *next;       /* +0 */
    struct obj *obj;         /* +2 */
    unsigned short price;    /* +4 */
};
extern struct bill *shop_bill;  /* DS:477e list of the items you owe for */
extern struct timer timers[NTIMER];  /* DS:4780 H 20 timer slots x 10 bytes, scanned each turn by main_loop */
#define ARRAY_LEN(a) (sizeof (a) / sizeof (a)[0])   /* number of elements of an array */
#define NOBJ 18             /* object types per class (potions, scrolls, wands, rings) */
extern const char *const potion_name[NOBJ];   /* DS:2d22  the real names of the 18 potion types ... */
extern const char *const scroll_name[NOBJ];   /* DS:2df8  ... scroll types */
extern const char *const wand_name[NOBJ];     /* DS:2ebc  ... wand types */
extern const char *const ring_name[NOBJ];     /* DS:2fcc  ... ring types, e.g. "regeneration" */
extern unsigned char objknown[20];  /* DS:4de8 1 potion, 2 scroll, 4 wand, 8 ring identified */
extern char *called_potion[NOBJ], *called_scroll[NOBJ], *called_wand[NOBJ], *called_ring[NOBJ];  /* DS:4b50,4c6e,4d10,4dc4 names given with 'call' */
extern int u_adornment;  /* DS:48c0 ring-effect slot for ring type 13 */
extern unsigned redraw_flags;  /* DS:4848 M bit flags OR'd by almost every command: 4,8,0x20,0x24,0xcc etc.; d8b5 (bot) runs when nonzero */
extern int topl_state;  /* DS:484a top line: 0 idle, 1 shown, 2 --More-- pending, 3 in use */
extern int maze_level;  /* DS:484c dungeon level of the bottom maze; 0 once it has been made */
extern int move_flag;  /* DS:484e the last command used up a turn */
extern int run_mode;  /* DS:4850 0 = not running, else run / travel mode */
extern int moved_flag;  /* DS:4852 you actually moved this command */
extern int opt_passgo;  /* DS:4854 option 'passgo' (off by default) */
extern int opt_clear;  /* DS:4856 option 'clear' (default 1) */
extern int opt_take;  /* DS:4858 option 'take' (default 1) */
extern int opt_takeask;  /* DS:485a M option 'takeask' */
extern int opt_list;  /* DS:485c M option 'list' */
extern pos_t u_pos;  /* DS:485e H player cell */
extern struct room * u_room;  /* DS:4860 M room containing player (roomat(u_pos)) */
extern struct obj * invent;  /* DS:4862 H player's inventory list head */
extern struct obj * uwep;  /* DS:4864 H wielded weapon (olet ')' tested) */
extern struct obj * uarm;  /* DS:4866 M worn body armor */
extern struct obj * uleft;  /* DS:4868 M left ring */
extern struct obj * uright;  /* DS:486a M right ring */
extern struct obj * uarms;  /* DS:486c L worn shield / other armor slot */
extern struct monst * u_stuck;  /* DS:486e L nonzero blocks stairs (swallowed or held) */
extern int u_oldx;  /* DS:4870 L copy of cx at last move */
extern int u_oldy;  /* DS:4872 L copy of cy at last move */
extern int u_hp;  /* DS:4874 H hit points (starts 12) */
extern int u_hpmax;  /* DS:4876 H max hit points (starts 12) */
extern int u_ac;  /* DS:4878 M armor class contribution (wear adds otyp-based value) */
extern unsigned u_gold;  /* DS:487a H gold (starting purchase budget x10; hack.lst score) */
extern int u_lev;  /* DS:487c L player level or Str (compare >13 in drink) */
extern int u_exp;  /* DS:487e experience points */
extern int u_wtcur;  /* DS:4880 M current carried weight */
extern int u_wtmax;  /* DS:4882 M weight capacity ('%d max') */
extern int u_lamps;  /* DS:4884 number of lit lamps/torches carried */
extern unsigned u_score_lo;  /* DS:4886 M points/exp, low word (long with 4888) */
extern int u_score_hi;  /* DS:4888 M points/exp, high word */
extern int u_str;  /* DS:488a strength */
extern int u_strmax;  /* DS:488c maximum strength */
extern int u_dmgbonus;  /* DS:488e damage bonus */
extern int u_tohit;  /* DS:4890 to-hit bonus */
extern int u_inshop;  /* DS:4892 nonzero while you are inside a shop */
extern int u_confuse_touch;  /* DS:4894 hands glow: next hit confuses the monster */
#define STR_MAX 26            /* the highest strength */
enum { HS_OK, HS_HUNGRY, HS_WEAK, HS_FAINTING };   /* values of u_hunger_state */
extern int u_hunger_state;  /* DS:4896 hunger state (not hungry .. fainting) */
extern int u_trap_turns;  /* DS:4898 turns left stuck in a trap */
extern int u_trap_is_pit;  /* DS:489a the trap holding you is a pit */
extern int u_swallowed;  /* DS:489c engulfed by a monster */
extern int u_fast;  /* DS:489e speeded up (acts on every turn) */
extern int u_confused;  /* DS:48a0 confusion (timer slot, or -1 permanent) */
extern int u_invisible;  /* DS:48a2 invisibility (timer slot) */
extern int u_blind;  /* DS:48a4 blindness (timer slot) */
extern int u_teleportitis;  /* DS:48a6 ring of teleportation: random teleports (slot 0 of the ring table) */
extern int u_aggravate;  /* DS:48a8 ring of aggravate monster */
extern int u_hunger_ring;  /* DS:48aa ring of hunger */
extern int u_monster_creation;  /* DS:48ac ring of monster creation: halves the random-spawn interval */
extern int u_berserk;  /* DS:48ae ring of berserking */
extern int u_regeneration;  /* DS:48b0 ring of regeneration */
extern int u_searching;  /* DS:48b2 ring of searching: search every turn */
extern int u_see_invisible;  /* DS:48b4 ring of see invisible */
extern int u_stealth;  /* DS:48b6 ring of stealth */
extern int u_another_chance;  /* DS:48b8 ring of another chance (saves you once) */
extern int u_poison_res;  /* DS:48ba ring of poison resistance */
extern int u_fire_cold_res;  /* DS:48bc ring of fire and cold resistance */
extern int u_magic_prot;  /* DS:48be ring of protection from magic */
extern int scr_x;  /* DS:48c2 H BIOS cursor column (scr_gotoxy) */
extern int scr_y;  /* DS:48c4 H BIOS cursor row */
extern int scr_lasty;  /* DS:48c6 M last cursor row */
extern int topl_cur;  /* DS:48c8 which of the two top-line buffers is current */
extern int topl_end0;  /* DS:48ca end column of the text in top-line buffer 0 */
extern int topl_end1;  /* DS:48cc end column of the text in top-line buffer 1 */
extern int last_key;  /* DS:48ce last command key */
extern int dlevel;  /* DS:48d0 H dungeon level number (init 1) */
extern int cx;  /* DS:48d2 H scratch x from pos2xy */
extern int cy;  /* DS:48d4 H scratch y from pos2xy */
extern int u_dir;  /* DS:48d6 direction delta chosen by getdir() */
extern unsigned moves;  /* DS:48d8 H game turn counter (score line, timers) */
#define COUNT_MAX 3276       /* a typed count above this takes no more digits (so it stays near 16 bits, without overflow) */
#define MULTI_RUN 0x50       /* a run adds this to multi; a multi above it is a run still going */
extern int multi;  /* DS:48da H <0 helpless countdown ('You can move again.'), >0 repeat count */
extern char linebuf[512];  /* DS:48fa M formatted message / object-name buffer (to 0x4972) */
extern int dirs[9];  /* DS:4972 H 9-int direction deltas in cell index units: n,ne,e,se,s,sw,w,nw,0 */
extern const char * potion_app_p[NOBJ];  /* DS:4b2c H 18 pointers: unidentified potion appearances (shuffled at start) */
extern const char * scroll_app_p[NOBJ];  /* DS:4c4a H 18 pointers: scroll labels (shuffled) */
extern const char * wand_app_p[NOBJ];  /* DS:4cec H wand materials (shuffled) */
extern const char * ring_app_p[NOBJ];  /* DS:4da0 H ring gems (shuffled) */
extern int nroom;  /* DS:4dfc M number of rooms (saved in level file) */
extern const char * killer;  /* DS:4dfe M death cause string pointer: 'died'/'quit'/'escaped' */
extern int hack_version_major;  /* DS:4f52 version number printed by the version command */
extern int hack_version_minor;  /* DS:4f54 minor part of the version number */
extern int corner_lines;  /* DS:4fa3 corner text list: lines so far */
extern unsigned rng_seed;  /* DS:4fa8 H LFSR state for rn2 (DS init 0; randomize adds DOS time) */
extern int rng_acc;  /* DS:4faa H accumulator inside d(n,x) */

/* constant tables (globals.c) */
extern struct permonst mon[8][7];          /* writable: genocide clears mlet */
extern struct permonst mon_extra[3];   /* [0] vampire bat, [1] shopkeeper, [2] guard */
extern const char *const trapname[10];
extern const char *const foodname[11];

/* ---- library replacements (port.c) ---- */
int  rn2(int n);          /* LFSR, bit-exact with EXE f616 */
int  rnd(int n);          /* rn2(n)+1 */
int  rn1(int x, int y);   /* rn2(x)+y */
int  d(int n, int x);     /* n + sum of n rn2(x) */
void randomize(void);
void pos2xy(pos_t p);     /* sets cx, cy */
#define POS_X(p) ((p) / ROWNO)
#define POS_Y(p) ((p) % ROWNO)
MALLOC_LIKE void *alloc(unsigned n);

#define LEVL(p) (levl[p])

/* monster standing on cell p */
#define mon_at(p) ((struct monst *)find_by_pos((p), fmon))

/* room special types (struct room.fl) */
enum {
    ROOM_ORDINARY = 0,
    ROOM_SHOP = 1,         /* 'Welcome to %s's %s.' */
    ROOM_WALLS = 2,        /* doors lock and a wall slides in once you step from a door into the room */
    ROOM_LOCK_ENTRY = 3,   /* locks the door you came in by ('You hear a click.') */
    ROOM_LOCK_EXIT = 4,    /* locks doors you walk onto from inside */
    ROOM_COLORS = 5,       /* painted in strange colors / 'strangely happy to be out' */
    ROOM_BOMB = 6,         /* smells funny; explosion timer */
    ROOM_SMELLY = 7,
    ROOM_BOULDER = 8,      /* evil; boulder timer */
    ROOM_SUMMON = 9,       /* monster-summoning timer */
    ROOM_VANISH = 10,      /* doors turn into (secret) wall once you step from a door into the room */
    ROOM_HAPPY = 11,       /* 'You feel unusually happy.' / sad on leaving */
    ROOM_END = -200        /* room.fl of the entry after the last room */
};

/* trap types (struct trap.ttype & 0xfeff); bit 0x100 = already discovered */
enum { TR_TRAPDOOR, TR_WATER, TR_SLEEPGAS, TR_BEARTRAP, TR_ARROW, TR_DART, TR_TELEP, TR_PIT,
       TR_ROCK, TR_MONSTER };
#define TRAP_SEEN 0x100
#define TRAP_TYPE_MASK 0xfeff   /* ttype & TRAP_TYPE_MASK = the trap type (TR_*) */

/* lookups on the {next, pos} lists (floor objects, traps/gold) */
#define obj_at(p)       ((struct obj *)find_by_pos((p), fobj))        /* floor object on cell p */
#define trap_at(p)      ((struct trap *)find_by_pos((p), ftrap))      /* the trap on cell p */
#define gold_at(p)      ((struct gold *)find_by_pos((p), fgold))      /* the gold pile on cell p */
/* unlink a list node (EXE f560) and free it (EXE f514); `headp` is the address of the list-head variable */
#define list_unlink_free(headp, node) do { unlink_node((node), (headp)); free(node); } while (0)

#endif /* HACK_H */
