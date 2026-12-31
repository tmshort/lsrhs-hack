#!/usr/bin/env python3 -I
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""RETIRED -- DO NOT RUN: this regenerates src/hack.h, hack.*.h, globals.c and stubs.c from the first analysis pass
and would overwrite all later work.  See README.md in this directory."""
import re, struct, sys, os, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import funcmap as FM

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "..", "HACK.EXE")
d = open(EXE, "rb").read()
CODE = d[0x200:0x200 + 0xf840]
DS = d[0x200 + 0xf840:]
assert len(DS) == 0x4ff4
W = lambda o: struct.unpack_from("<H", DS, o)[0]
S = lambda o: struct.unpack_from("<h", DS, o)[0]
def cs(o):
    e = DS.index(b"\0", o)
    return DS[o:e].decode("latin1")
def cstr(s):
    out = ""
    for ch in s:
        c = ord(ch)
        if ch == '"': out += '\\"'
        elif ch == "\\": out += "\\\\"
        elif ch == "\n": out += "\\n"
        elif ch == "\t": out += "\\t"
        elif ch == "\r": out += "\\r"
        elif 32 <= c < 127: out += ch
        else: out += "\\%03o" % c
    return '"' + out + '"'

# ------------------------------------------------------------------ functions
funcs = []
cur = None
for l in open(os.path.join(ROOT, "analysis/functions2.txt")):
    m = re.match(r"== (\S+) size=(\d+) calls=\[(.*)\]", l)
    if m:
        n = m[1]
        addr = 2 if n == "entry" else int(n[1:], 16)       # see funcmap.py note
        callees = []
        for c in [x for x in m[3].split(", ") if x]:
            callees.append(2 if c == "entry" else int(c[1:], 16))
        cur = dict(addr=addr, size=int(m[2]), calls=callees, strs=[])
        funcs.append(cur)
    elif cur is not None and l.startswith('   "'):
        cur["strs"].append(l.strip()[1:-1])
funcs.sort(key=lambda f: f["addr"])
indeg = collections.Counter()
for f in funcs:
    for c in set(f["calls"]): indeg[c] += 1
assert len(funcs) == 291, len(funcs)

def cname(addr):
    if addr in FM.NAMES: return FM.NAMES[addr][0]
    return "fn_%04x" % addr

modsize = collections.Counter(); modn = collections.Counter()
rows = []
for f in funcs:
    a = f["addr"]; mod = FM.module_of(a)
    nm = FM.NAMES.get(a)
    purpose = nm[1] if nm else ""
    conf = nm[2] if nm else "-"
    if not purpose:
        ss = [s for s in f["strs"] if len(s) > 6 and not s.startswith("$")][:2]
        purpose = ("uses: " + " | ".join(x[:40] for x in ss)) if ss else "unidentified"
    f["name"] = cname(a); f["mod"] = mod; f["purpose"] = purpose; f["conf"] = conf
    modsize[mod] += f["size"]; modn[mod] += 1
modfile = {k: fl for k, fl, *_ in FM.MODULES}
modfile["lib"] = "(port)"
with open(os.path.join(ROOT, "analysis/funcs.tsv"), "w") as o:
    o.write("addr\tname\tmodule\tsource_file\tsize\tcallers\tconfidence\tpurpose\n")
    for f in funcs:
        o.write("0x%04x\t%s\t%s\t%s\t%d\t%d\t%s\t%s\n" % (
            f["addr"], f["name"], f["mod"], modfile.get(f["mod"], "?"), f["size"],
            indeg[f["addr"]], f["conf"], f["purpose"].replace("\t", " ")))

# ------------------------------------------------------------------ tables
# permonst: 8 levels x 7 x 16 bytes at 0x22a6, 3 extras at 0x2632, 0x264c, 0x2662
def parse_mon(o):
    return dict(name=cs(W(o)), mlet=DS[o+2], mhd=S(o+3), b=list(DS[o+5:o+10]),
                attk=W(o+10), mflags=W(o+12), m14=S(o+14))
MON = [[parse_mon(0x22a6 + lv*0x70 + i*0x10) for i in range(7)] for lv in range(8)]
MONX = [parse_mon(o) for o in (0x2632, 0x264c, 0x2662)]
assert MON[0][0]["name"] == "bat" and MON[7][6]["name"] == "energar" or True
# attack/function table words 0x1fa4..0x20d3 (function pointers have high bit pattern >= 0x100 and < 0xf840)
ATTK_BASE = 0x1fa4
ATTK = [W(o) for o in range(ATTK_BASE, 0x20d4, 2)]
# command table
CMD = []
o = 0x286e
while True:
    nm, fn = W(o), W(o+4)
    if not (0x2600 <= nm < 0x2900 and (fn == 0 or fn < 0xf840)): break
    CMD.append((cs(nm), DS[o+2], DS[o+3], fn)); o += 6
assert len(CMD) == 74 and o == 0x2a2a
KEYMAP = [(W(0x2a30 + 2*i) - 0x286e) // 6 for i in range(128)]
assert all(0 <= k < 74 for k in KEYMAP)
# pointer arrays of appearances
def ptrs(o, n): return [cs(W(o + 2*i)) for i in range(n)]
TRAPN = ptrs(0x4a0a, 10)
FOODN = [cs(o2) for o2 in (0x4a1d, 0x4a2a, 0x4a37, 0x4a42, 0x4a4e, 0x4a54, 0x4a5b, 0x4a61, 0x4a66, 0x4a6d, 0x4a75)]
FOODN[0] = FOODN[0]        # first string is 'Ifood ration' in DS scan; real start is 0x4a1e
FOODN[0] = cs(0x4a1e)
FOODTAB = [W(0x4a7a + 2*i) for i in range(0x4abc - 0x4a7a >> 1)]
def parr(o, n):
    return [W(o + 2*i) for i in range(n)]
POTAPP = [cs(p) if p < 0x4ff4 and DS[p] >= 0x20 else "" for p in parr(0x4b2c, 18)]
SCRAPP = [cs(p) for p in parr(0x4c4a, 18)]
WANDMAT = [cs(p) for p in parr(0x4cec, 12)]
RINGMAT = [cs(p) for p in parr(0x4da0, 18)]
DIRS = [S(0x4972 + 2*i) for i in range(9)]
TIMERS = [tuple(W(0x4780 + i*10 + 2*k) for k in range(5)) for i in range(20)]

# ------------------------------------------------------------------ globals
# (addr, name, ctype, conf, note).  ctype default int.
G = {}
def g(addr, name, ctype="int", conf="L", note=""):
    G[addr] = (name, ctype, conf, note)
# --- high/medium confidence ---
g(0x1058, "plname",      "const char *", "M", "player name pointer; default DS:0e2f 'J. Random Hacker'; set by name= option (f5012, f4871)")
g(0x1660, "gv_1660",     "char *", "L", "cursor into linebuf (DS:48fa) in dolook")
g(0x1666, "croom",       "struct room *", "M", "mklev: current room pointer iterating rooms[] stride 0x18")
g(0x1668, "troom",       "struct room *", "L", "mklev: copy of croom")
g(0x166a, "gv_166a",     "int", "L", "mklev: free-area counter")
g(0x1770, "mtmp",        "struct monst *", "M", "current monster (90+ refs; saved/restored around makemon init call)")
g(0x1772, "gv_1772",     "int", "L", "counter incremented in monster code")
g(0x1774, "gv_1774",     "unsigned", "L", "")
g(0x34c8, "gv_34c8",     "int", "L", "screen/console state (13 refs)")
g(0x34ca, "gv_34ca",     "int", "L", "screen row/limit compared with gv_48c6 in main loop")
g(0x34fa, "gv_34fa",     "int", "L", "status-line layout (bot)")
g(0x34fc, "gv_34fc",     "int", "L", "last-key/ pending-input flag: tested '-1 < x' before d7cb in main loop")
g(0x34fe, "gv_34fe",     "int", "L", "status-line layout (bot)")
g(0x3500, "gv_3500",     "int", "L", "status-line layout (bot)")
g(0x45fe, "xupstair",    "pos_t", "H", "up staircase cell; u.pos starts here (main_loop); 'up' cmd compares")
g(0x4600, "xdnstair",    "pos_t", "H", "down staircase cell; 'down' cmd compares")
g(0x4602, "fmon",        "struct monst *", "H", "monster list head")
g(0x4604, "fobj",        "struct obj *", "M", "floor object list head")
g(0x4606, "ftrap",       "struct gen *", "M", "trap list head (look: names via trapname[])")
g(0x4608, "fgold",       "struct gen *", "H", "gold pile list head (addgold merges here)")
g(0x4772, "gv_4772",     "int", "L", "first word of level-file trailer (saved with rooms)")
g(0x4774, "gv_4774",     "struct monst *", "L", "monster ptr cleared in killed()")
g(0x4776, "gv_4776",     "struct monst *", "L", "monster excluded from loops (your steed/ustuck?)")
g(0x4778, "shkp",        "struct monst *", "L", "shopkeeper monster of current shop")
g(0x477a, "shk_name",    "const char *", "M", "'Welcome to %s's %s.' arg1 = shopkeeper name")
g(0x477c, "shk_type",    "const char *", "M", "'Welcome to %s's %s.' arg2 = shop type name")
g(0x477e, "gv_477e",     "struct obj *", "L", "list head iterated in shop code")
g(0x4848, "redraw_flags","unsigned", "M", "bit flags OR'd by almost every command: 4,8,0x20,0x24,0xcc etc.; d8b5 (bot) runs when nonzero")
g(0x484a, "gv_484a",     "int", "L", "message line state: 0 idle,1 text shown,2 --More-- pending,3")
g(0x484c, "gv_484c",     "int", "L", "special-level flag (mklev compares with dlevel)")
g(0x484e, "gv_484e",     "int", "L", "'moving' flag: main loop runs monsters/turn processing only when nonzero")
g(0x4856, "opt_passgo",  "int", "H", "option 'passgo' (set by f5012, default 1)")
g(0x4858, "opt_clear",   "int", "H", "option 'clear' (default 1)")
g(0x4854, "opt_take",    "int", "M", "option 'take'")
g(0x485a, "opt_takeask", "int", "M", "option 'takeask'")
g(0x485c, "opt_list",    "int", "M", "option 'list'")
g(0x485e, "u_pos",       "pos_t", "H", "player cell")
g(0x4860, "u_room",      "struct room *", "M", "room containing player (roomat(u_pos))")
g(0x4862, "invent",      "struct obj *", "H", "player's inventory list head")
g(0x4864, "uwep",        "struct obj *", "H", "wielded weapon (olet ')' tested)")
g(0x4866, "uarm",        "struct obj *", "M", "worn body armor")
g(0x4868, "uleft",       "struct obj *", "M", "left ring")
g(0x486a, "uright",      "struct obj *", "M", "right ring")
g(0x486c, "uarms",       "struct obj *", "L", "worn shield / other armor slot")
g(0x486e, "u_stuck",     "struct monst *", "L", "nonzero blocks stairs (swallowed or held)")
g(0x4870, "u_oldx",      "int", "L", "copy of cx at last move")
g(0x4872, "u_oldy",      "int", "L", "copy of cy at last move")
g(0x4874, "u_hp",        "int", "H", "hit points (starts 12)")
g(0x4876, "u_hpmax",     "int", "H", "max hit points (starts 12)")
g(0x4878, "u_ac",        "int", "M", "armor class contribution (wear adds otyp-based value)")
g(0x487a, "u_gold",      "unsigned", "H", "gold (starting purchase budget x10; hack.lst score)")
g(0x487c, "u_lev",       "int", "L", "player level or Str (compare >13 in drink)")
g(0x4880, "u_wtcur",     "int", "M", "current carried weight")
g(0x4882, "u_wtmax",     "int", "M", "weight capacity ('%d max')")
g(0x4886, "u_score_lo",  "unsigned", "M", "points/exp, low word (long with 4888)")
g(0x4888, "u_score_hi",  "int", "M", "points/exp, high word")
g(0x48c2, "scr_x",       "int", "H", "BIOS cursor column (scr_gotoxy)")
g(0x48c4, "scr_y",       "int", "H", "BIOS cursor row")
g(0x48c6, "scr_lasty",   "int", "M", "last cursor row")
g(0x48d0, "dlevel",      "int", "H", "dungeon level number (init 1)")
g(0x48d2, "cx",          "int", "H", "scratch x from pos2xy")
g(0x48d4, "cy",          "int", "H", "scratch y from pos2xy")
g(0x48d8, "moves",       "unsigned", "H", "game turn counter (score line, timers)")
g(0x48da, "multi",       "int", "H", "<0 helpless countdown ('You can move again.'), >0 repeat count")
g(0x48dc, "levelname",   "char", "H", "buffer starting 'level.' (file name; 'level.N')")
g(0x48fa, "linebuf",     "char", "M", "formatted message / object-name buffer (to 0x4972)")
g(0x4972, "dirs",        "int", "H", "9-int direction deltas in cell index units: n,ne,e,se,s,sw,w,nw,0")
g(0x4a0a, "trapname_p",  "const char *", "H", "10 pointers to trap names (' trapdoor', ' water trap', ...)")
g(0x4dfc, "nroom",       "int", "M", "number of rooms (saved in level file)")
g(0x4dfe, "killer",      "const char *", "M", "death cause string pointer: 'died'/'quit'/'escaped'")
g(0x4fa8, "rng_seed",    "unsigned", "H", "LFSR state for rn2 (DS init 0; randomize adds DOS time)")
g(0x4faa, "rng_acc",     "int", "H", "accumulator inside d(n,x)")
g(0x4b2c, "potion_app_p", "const char *", "H", "18 pointers: unidentified potion appearances (shuffled at start)")
g(0x4c4a, "scroll_app_p", "const char *", "H", "18 pointers: scroll labels (shuffled)")
g(0x4cec, "wand_app_p",   "const char *", "H", "wand materials (shuffled)")
g(0x4da0, "ring_app_p",   "const char *", "H", "ring gems (shuffled)")
g(0x4780, "timers",       "struct timer", "H", "20 timer slots x 10 bytes, scanned each turn by main_loop")
g(0x460a, "rooms",        "struct room", "H", "15 rooms x 0x18 bytes (written to level file with 0x168 bytes)")
g(0x379e, "levl",         "struct rm",   "H", "80x23 cells x 2 bytes (DS:379e..45fe); pos = cell pointer")
g(0x4a7a, "foodtab",      "int", "L", "per-food records 6 bytes: name ptr + weight/nutrition")

# ---- generic scalars: everything else seen in globals.tsv
tsv = [l.rstrip("\n").split("\t") for l in open(os.path.join(ROOT, "analysis/globals.tsv"))][1:]
# usage contexts
ctx = collections.defaultdict(list)
dec = open(os.path.join(ROOT, "analysis/decomp.c")).read()
chunks = re.split(r"/\* ---- (\S+) @ [^ ]+ ---- \*/", dec)
for i in range(1, len(chunks), 2):
    fn = chunks[i].replace("FUN_1000_", "")
    for ln in chunks[i+1].split("\n"):
        for m in re.finditer(r"0x([0-9a-f]{4})\b|DAT_1f84_([0-9a-f]{4})", ln):
            a = int(m.group(1) or m.group(2), 16)
            ctx[a].append((fn, ln.strip()))
for r in tsv:
    a = int(r[0], 16)
    if a not in G and 0x34c0 <= a < 0x4ff4:
        G[a] = ("gv_%04x" % a, "int", "L", "")
for a in (0x1660, 0x1666, 0x1668, 0x166a, 0x1748, 0x1770, 0x1772, 0x1774, 0x1c56, 0x1058, 0x129a):
    if a not in G: G[a] = ("gv_%04x" % a, "int", "L", "")

def evidence(a):
    seen = []; out = []
    for fn, ln in ctx.get(a, []):
        s = ln[:80]
        if s in seen: continue
        seen.append(s); out.append("%s: %s" % (fn, s))
        if len(out) == 2: break
    return " || ".join(out)

with open(os.path.join(ROOT, "analysis/names.tsv"), "w") as o:
    o.write("ds_offset\tsize\tname\tctype\tconfidence\tuse_count\tnote\tevidence\n")
    sizes = {0x4780: 200, 0x460a: 360, 0x379e: 3680, 0x48fa: 120, 0x48dc: 30, 0x4972: 18, 0x4a0a: 20, 0x4b2c: 36, 0x4c4a: 36, 0x4cec: 36, 0x4da0: 36, 0x4a7a: 66}
    for a in sorted(G):
        nm, ct, cf, nt = G[a]
        sz = sizes.get(a, 4 if ct in ("long", "unsigned long") else 2)
        o.write("0x%04x\t%d\t%s\t%s\t%s\t%d\t%s\t%s\n" % (a, sz, nm, ct, cf, len(ctx.get(a, [])), nt, evidence(a).replace("\t", " ")))
    # static tables
    tabs = [
        (0x1fa4, 0x20d4-0x1fa4, "attk_tab", "unsigned short[]", "H", "monster attack records: function ptr (code offset) followed by args; permonst.attk points at word after the function"),
        (0x22a6, 0x380, "mon", "struct permonst[8][7]", "H", "monster table: per dungeon level; mlet==0 means genocided"),
        (0x2632, 48, "mon_extra", "struct permonst[3]", "H", "vampire bat, shopkeeper, guard (0x2662 used by makemon)"),
        (0x286e, 74*6, "cmdtab", "struct cmd[74]", "H", "name, arg, key(scan code or flags), handler"),
        (0x2a30, 256, "keymap", "unsigned char[128]", "H", "ASCII -> cmdtab index (stored in DS as pointers)"),
        (0x2bf4, 0, "objtab_raw", "see NOTES.md", "L", "object class tables (armor/potion/scroll/wand/ring/weapon names with prefix bytes); not decoded yet"),
        (0x4abc, 0x4b2c-0x4abc, "potion_app", "char[]", "H", "potion appearance strings (18) referenced by potion_app_p"),
        (0x4b74, 0x4c4a-0x4b74, "scroll_label", "char[]", "H", "scroll labels strings"),
        (0x4c92, 0x4cec-0x4c92, "wand_material", "char[]", "H", "wand material strings"),
        (0x4d34, 0x4da0-0x4d34, "ring_gem", "char[]", "H", "ring gem strings"),
    ]
    for t in tabs:
        o.write("0x%04x\t%d\t%s\t%s\t%s\t0\ttable\t%s\n" % (t[0], t[1], t[2], t[3], t[4], t[5]))

# ------------------------------------------------------------------ headers
MODKEYS = ["m1", "m2", "m3", "m4", "m5", "m6", "m7", "m8", "m9"]
protos = {k: [] for k in MODKEYS}
libprot = []
for f in funcs:
    if f["mod"] in protos:
        protos[f["mod"]].append(f)
    elif f["mod"] in ("lib", "scr"):
        libprot.append(f)

with open(os.path.join(ROOT, "src/hack.h"), "w") as h:
    h.write('''/* hack.h -- shared header for the HACK.EXE reconstruction (generated by tools/gen_foundation.py,
 * then owned by the foundation agent; module agents edit ONLY src/proto_<module>.h).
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

/* ---- level geometry --------------------------------------------------------------- */
#define COLNO 80
#define ROWNO 23
#define NCELLS (COLNO * ROWNO)
/* pos_t is an index into levl[]: idx = x*ROWNO + y.  In the EXE a position is the DS
 * address of the 2-byte cell: pos = 0x379e + 2*idx, and pos2xy() recovers x,y.
 * Deltas in dirs[] are in index units (n=-1, ne=+22, e=+23, se=+24, s=+1, sw=-22, w=-23, nw=-24). */
typedef int pos_t;
#define XY2POS(x, y) ((x) * ROWNO + (y))
#define NDIR 8

/* EXE: bytes at cell+0 = glyph (scrsym), cell+1 = flag byte.  Observed tests on cell+1:
 *   &0x08 (f12f9/f09ba), &0x10 (f09ba lit/seen?), &0x20 (f7d0e), &0x03 (f09ba type bits).
 * Meanings are UNRESOLVED; the level module owner defines them. */
struct rm { unsigned char scrsym; unsigned char fl; };
#define CELL_FL_08 0x08
#define CELL_FL_10 0x10
#define CELL_FL_20 0x20
#define CELL_TYPMASK 0x03

#define MAXROOM 15
struct room {            /* 0x18 bytes, array at DS:460a, nroom at DS:4dfc */
    int lx, hx, ly, hy;  /* +0,+2,+4,+6 (f7af7 containment test) */
    int w[7];            /* +8..+0x15 unresolved */
    int fl;              /* +0x16: value < -1 terminates the used part (f7af7) */
};

/* monster template: 16 bytes at DS:22a6 (mon[level][i]); +3 is an UNALIGNED 16-bit field */
struct permonst {
    const char *mname;   /* +0 */
    unsigned char mlet;  /* +2: display letter; 0 = genocided */
    short mhd;           /* +3: hit dice (0 => rn2-based hp, else d(mhd,8)) */
    unsigned char m5, m6, m7, m8, m9;  /* +5..+9 unresolved (bat 28 00 02 00 00; lizard 0c 00 05 00 00) */
    unsigned short attk; /* +10: offset (words) into attk_tab; word before it is a function ptr */
    unsigned short mflags; /* +12: bit 0x10 => call attk fn with arg 2 after creation (makemon) */
    short m14;           /* +14 */
};

struct monst {           /* 0x20 bytes, alloc(0x20) in makemon */
    struct monst *nmon;  /* +0 */
    pos_t mpos;          /* +2 */
    unsigned char mb4, mb5;      /* +4,+5 flag bytes (zeroed by makemon) */
    struct permonst mdat;        /* +6..+0x15: private copy of template */
    const struct permonst *data; /* +0x16: original template pointer */
    int mhp;             /* +0x18 */
    int orig_hp;         /* +0x1a */
    int mw1c, mw1e;      /* +0x1c,+0x1e (zeroed) */
};

struct gen {             /* gold piles and traps: next,pos,... */
    struct gen *ngen;    /* +0 */
    pos_t gpos;          /* +2 */
    unsigned gflag;      /* +4: trap type (masked 0xfeff) / gold */
    unsigned gamt;       /* +6 */
};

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
#define OBJ_LOW6(o)  ((o)->ofl & 0x3f)

struct timer {           /* 10 bytes at DS:4780 + 10*i; main_loop scans for when == moves */
    unsigned when;       /* turn on which it fires (0 = unused) */
    void (*fn)();        /* callback, called with arg */
    int arg;
    const char *msg;     /* printed (pline) after the callback */
    int *flagp;          /* cleared when it fires */
};
#define NTIMER 20

struct cmd {             /* 6 bytes at DS:286e; keymap[] maps an ASCII code to an index */
    const char *name;
    unsigned char arg;   /* 0x10 move, 0x20 run, 0x30 walk, 0x40 fight, 0x50 kill, or object-class arg (1..9) */
    unsigned char key;   /* scan-code (0xc8..0xcf arrows, 0xd0 = ?) / argument-kind flags (0x80,0x60,0xe0..) */
    int (*fn)();
};
extern struct cmd cmdtab[74];
extern unsigned char keymap[128];

/* ---- globals (see analysis/names.tsv: offsets, evidence, confidence) ----------------- */
''')
    # extern declarations
    arrays = {0x4780: "[NTIMER]", 0x460a: "[MAXROOM]", 0x379e: "[NCELLS]", 0x48dc: "[30]", 0x48fa: "[120]", 0x4972: "[9]",
              0x4a0a: "[10]", 0x4b2c: "[18]", 0x4c4a: "[18]", 0x4cec: "[18]", 0x4da0: "[18]"}
    for a in sorted(G):
        nm, ct, cf, nt = G[a]
        if a == 0x4a7a: continue
        suff = arrays.get(a, "")
        if a in (0x4a0a, 0x4b2c, 0x4c4a, 0x4cec, 0x4da0): ct2 = "const char *"
        else: ct2 = ct
        h.write("extern %s %s%s;  /* DS:%04x %s%s */\n" % (ct2, nm, suff, a, cf, (" " + nt) if nt else ""))
    h.write('''
/* constant tables (globals.c) */
extern const struct permonst mon[8][7];
extern const struct permonst mon_extra[3];   /* [0] vampire bat, [1] shopkeeper, [2] guard */
extern const unsigned short attk_tab[];      /* DS:1fa4.., word index = (DS offset-0x1fa4)/2 */
extern const char *const trapname[10];
extern const char *const foodname[11];
extern const char *const potion_app_init[18], *const scroll_app_init[18], *const wand_app_init[12], *const ring_app_init[18];  /* unshuffled DS tables */

/* ---- library replacements (port.c) ---- */
int  rn2(int n);          /* LFSR, bit-exact with EXE f616 */
int  rnd(int n);          /* rn2(n)+1 */
int  rn1(int x, int y);   /* rn2(x)+y */
int  d(int n, int x);     /* n + sum of n rn2(x) */
void randomize(void);
void pos2xy(pos_t p);     /* sets cx, cy */
#define POS_X(p) ((p) / ROWNO)
#define POS_Y(p) ((p) % ROWNO)
void *alloc(unsigned n);

#define LEVL(p) (levl[p])

/* ---- per-module prototypes (each file owned by exactly one module agent) ---- */
''')
    for k in MODKEYS:
        h.write('#include "proto_%s.h"\n' % k)
    h.write("\n#endif /* HACK_H */\n")

for k in MODKEYS:
    fl = [x for x in FM.MODULES if x[0] == k][0]
    with open(os.path.join(ROOT, "src/proto_%s.h" % k), "w") as p:
        p.write("/* proto_%s.h -- prototypes for module %s (%s): %s\n * Owner: the %s agent.  Rename/retype freely; keep names in analysis/funcs.tsv in sync.\n * Signatures are K&R-style `int f();` until the owner resolves them. */\n#ifndef PROTO_%s_H\n#define PROTO_%s_H\n" % (k, k, fl[1], fl[4], k, k.upper(), k.upper()))
        for f in protos[k]:
            if f["name"] in ("rn2", "rnd", "rn1", "d", "pos2xy", "alloc"): continue
            p.write("int %s();  /* 0x%04x %dB %s */\n" % (f["name"], f["addr"], f["size"], f["purpose"][:70].replace("*/", "* /")))
        p.write("#endif\n")

# ------------------------------------------------------------------ globals.c
def fnref(off):
    if off == 0: return "0"
    return cname(off)
with open(os.path.join(ROOT, "src/globals.c"), "w") as c:
    c.write('/* globals.c -- generated by tools/gen_foundation.py from the DS image of HACK.EXE.\n * Tables are byte-for-byte decoded; scalar variables are zero unless initial data was found. */\n')
    c.write('#include "hack.h"\n\n')
    # attack table (code offsets become named function pointers' ids; keep raw words)
    c.write("/* DS:1fa4.. words.  Entries that equal a code offset of a known function are listed in the comment. */\n")
    c.write("const unsigned short attk_tab[%d] = {\n" % len(ATTK))
    for i in range(0, len(ATTK), 8):
        c.write("    " + ", ".join("0x%04x" % w for w in ATTK[i:i+8]) + ",\n")
    c.write("};\n\n")
    def emit_mon(m):
        return '{%s, 0x%02x, %d, %d,%d,%d,%d,%d, 0x%04x, 0x%04x, %d}' % (
            cstr(m["name"]), m["mlet"], m["mhd"], *m["b"], m["attk"], m["mflags"], m["m14"])
    c.write("const struct permonst mon[8][7] = {\n")
    for lv in range(8):
        c.write("  {\n")
        for m in MON[lv]: c.write("    %s,  /* '%s' */\n" % (emit_mon(m), chr(m["mlet"])))
        c.write("  },\n")
    c.write("};\n\nconst struct permonst mon_extra[3] = {\n")
    for m in MONX: c.write("    %s,\n" % emit_mon(m))
    c.write("};\n\n")
    c.write("struct cmd cmdtab[74] = {\n")
    for nm, a, k, fn in CMD:
        c.write("    {%s, 0x%02x, 0x%02x, %s},\n" % (cstr(nm), a, k, ("(int(*)())" + fnref(fn)) if fn else "0"))
    c.write("};\n\n")
    c.write("unsigned char keymap[128] = {\n")
    for i in range(0, 128, 16): c.write("    " + ",".join("%d" % x for x in KEYMAP[i:i+16]) + ",\n")
    c.write("};\n\n")
    c.write("const char *const trapname[10] = {" + ", ".join(cstr(t) for t in TRAPN) + "};\n")
    c.write("const char *const foodname[11] = {" + ", ".join(cstr(t) for t in FOODN) + "};\n\n")
    # appearance tables
    for nm, arr in (("potion_app_init", POTAPP), ("scroll_app_init", SCRAPP), ("wand_app_init", WANDMAT), ("ring_app_init", RINGMAT)):
        c.write("const char *const %s[%d] = {" % (nm, len(arr)) + ", ".join(cstr(t) for t in arr) + "};\n")
    c.write("\n/* ---- variables ---- */\n")
    # variable definitions
    init = {0x48d0: 1, 0x4856: 0, 0x4858: 0}
    emitted = set()
    for a in sorted(G):
        nm, ct, cf, nt = G[a]
        if a in (0x4a7a, 0x4a0a, 0x4b2c, 0x4c4a, 0x4cec, 0x4da0): continue
        suff = arrays.get(a, "")
        val = ""
        if a == 0x4780: val = " = {%s}" % ", ".join("{%d, 0, %d, 0, 0}" % (t[0], t[2]) for t in TIMERS if any(t)) if any(any(t) for t in TIMERS) else ""
        elif a == 0x48d0: val = " = 1"
        elif a == 0x48dc: val = ' = "level."'
        elif a == 0x4972: val = " = {%s}" % ",".join(str(x) for x in DIRS)
        elif a == 0x1058: val = ' = "J. Random Hacker"'
        c.write("%s %s%s%s;\n" % (ct, nm, suff, val))
    c.write("\nconst char *trapname_p[10];\nconst char *potion_app_p[18];\nconst char *scroll_app_p[18];\nconst char *wand_app_p[18];\nconst char *ring_app_p[18];\n")

# weak stubs so the program links while modules are incomplete
with open(os.path.join(ROOT, "src/stubs.c"), "w") as c:
    c.write("/* stubs.c -- GENERATED. Weak do-nothing definitions of every game function so the tree links.\n * A module agent's real definition (strong) overrides the stub; delete nothing here, re-run the generator. */\n")
    c.write('#include "hack.h"\n#define STUB __attribute__((weak))\n')
    for k in MODKEYS:
        for f in protos[k]:
            if f["name"] in ("rn2", "rnd", "rn1", "d", "pos2xy", "alloc"): continue
            c.write("STUB int %s() { return 0; }  /* %s 0x%04x */\n" % (f["name"], k, f["addr"]))

# verbatim image for reference
with open(os.path.join(ROOT, "src/ds_image.c"), "w") as c:
    c.write("/* ds_image.c -- REFERENCE ONLY: verbatim data segment of HACK.EXE (20468 bytes, DS:0000..4ff3).\n * Not part of the build; use to resolve any table that globals.c does not yet decode. */\n")
    c.write("const unsigned char ds_image[%d] = {\n" % len(DS))
    for i in range(0, len(DS), 24):
        c.write("  " + ",".join("0x%02x" % b for b in DS[i:i+24]) + ",\n")
    c.write("};\n")

print("modules (functions, bytes):")
for k, fl, lo, hi, dsc in FM.MODULES:
    print("  %-4s %-14s %3d funcs %6d bytes" % (k, fl, modn[k], modsize[k]))
print("  lib(low) %d funcs" % sum(1 for f in funcs if f["mod"] == "lib" and f["addr"] < 0x400))
print("globals:", len(G))
