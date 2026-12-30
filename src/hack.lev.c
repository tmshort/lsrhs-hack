/* hack.lev.c -- module m4 of the HACK.EXE reconstruction (EXE code 0x5f55..0x7d0e).
 *
 * Level generation (rooms, corridors, doors, shops, the bottom "maze" level), gold/trap creation,
 * the main program loop (EXE f76f6, the original main), the monster-move driver, and a few small
 * list/geometry helpers.
 *
 * Conventions used throughout (see analysis/NOTES.md and NOTES_m4.md):
 *  - A position is an index into levl[]: pos = x*ROWNO + y.  The EXE used the DS address of the
 *    2-byte cell (0x379e + 2*idx); "cell +/- 2 bytes" is idx +/- 1 and "+/- 0x2e bytes" is idx +/- 23.
 *    "No position" (the EXE's NULL) is 0 for monsters/doors/stairs (idx 0 is never a legal cell) and -1
 *    where a function returns a cell.
 *  - levl[p].scrsym is the glyph byte (IBM PC code page 437 box-drawing codes for walls),
 *    levl[p].fl & 7 is the cell type (CT_*), the upper bits are flags (CF_*).
 *  - Rooms store their WALL rectangle: lx/hx/ly/hy are the coordinates of the walls, the floor is
 *    lx+1..hx-1, ly+1..hy-1.
 */
#include <stdint.h>
#include "hack.h"
#include "port.h"

/* ---- cell types (levl[p].fl & 7) ---------------------------------------------------------- */
#define CT_STONE   0   /* solid rock / unused */
#define CT_CORNER  1   /* room wall corner */
#define CT_WALL    2   /* straight wall segment (only these can become doors) */
#define CT_SDOOR   3   /* secret door: looks like wall until found (e473 turns it into type 4)  GUESS name */
#define CT_DOOR    4   /* ordinary door, glyph 0xce */
#define CT_NODOOR  5   /* doorless doorway, glyph 0xb1  GUESS name */
#define CT_CORR    6   /* corridor, glyph 0xb1 */
#define CT_ROOM    7   /* room floor, glyph 0xb0 */

/* ---- cell flag bits (levl[p].fl & ~7) ------------------------------------------------------ */
#define CF_LIT     0x10   /* room cell is lit (set via set_cell_lit)  GUESS */
#define CF_MARK    0x20   /* scratch mark while building (corridor search / maze "unvisited"); display code reuses it */
#define CF_OBJ     0x80   /* gold or object lying here  GUESS */

/* ---- glyphs (code page 437) ---------------------------------------------------------------- */
#define G_CORR     0xb1
#define G_DOOR     0xce
#define G_FLOOR    0xb0
#define G_HWALL    0xc4
#define G_VWALL    0xb3
#define G_TL       0xda
#define G_BL       0xc0
#define G_TR       0xbf
#define G_BR       0xd9

/* ---- the first-pass names in hack.h for DS:4604/DS:4608 are swapped: --------------------------
 * DS:4604 (hack.h "fobj") is the list of GOLD piles (struct gen: next,pos,amount; mkgold adds there),
 * DS:4608 (hack.h "fgold") is the list of floor OBJECTS (struct obj; addobj/mkobj_at use it). */
#define gold_list   fgold
#define floor_objs  fobj

/* ---- globals whose hack.h names/types are wrong for the uses in this module (see NOTES_m4.md) -- */
#define shop_door   shk_pos         /* DS:4778 holds the shop door position (pos_t, stored in a pointer var) */
#define maze_level  gv_484c      /* DS:484c: dungeon level of the bottom maze, rn1(6,25) at game start; cleared once made */
#define obj_class_sel gv_1748    /* DS:1748: object class to generate in mkobj_at (0 = random); set while stocking a shop */

/* ---- main-loop state flags (names are guesses from usage) ----------------------------------- */
#define u_moving     gv_484e     /* nonzero: a turn is being processed */
#define u_fast       gv_489e     /* m7 calls it the 'slow' flag; effect here: monsters only move on even turns  GUESS */
#define u_aggravate  gv_48ac     /* GUESS: halves the interval of random monster generation */
#define u_hallu      gv_48a6     /* GUESS: random full-screen redraws (1/95 per turn) */
#define u_searching  gv_48b2     /* GUESS: automatic search each turn */
#define u_swallowed  gv_489c     /* GUESS: nonzero => inventory spills into u_stuck instead of the floor */
#define u_lifesaved  gv_48b8     /* GUESS: nonzero => death is survivable (no done("died")) */
#define u_run        gv_4850     /* GUESS: running/travel mode flag, changes countdown of 'multi' */
#define msg_state    gv_484a     /* message line state: 0 idle, 1 text shown, 2 --More-- pending */
#define key_pending  gv_34fc     /* >=0 means a key is available / input state (tested before flush_dirty) */
#define u_str        gv_488a     /* GUESS: strength */
#define u_strmax     gv_488c     /* GUESS: maximum strength */

/* Cell pre-image: the 24 cells before levl[0] (x=-1 column) lie in the EXE's DS string pool and are read by
 * create_room when it probes x1-2 == -1.  Their flag bytes (byte 1 of each 2-byte cell) are reproduced here. */
static const unsigned char pre_levl[48] = {
    99, 99, 101, 112, 116, 63, 0, 116, 104, 101, 109, 0, 105, 116, 0, 32, 78, 100, 0, 20, 0, 10, 0, 70,
    0, 5, 0, 10, 0, 0, 114, 117, 98, 121, 0, 115, 105, 108, 118, 101, 114, 0, 105, 118, 111, 114, 121, 0
};

/* The 9 shop kinds (DS:1712, 6 bytes each: shopkeeper name, shop type name, object class char). */
static const struct { const char *keeper; const char *type; int oclass; } shop_tab[9] = {
    { "Ralph",   "Random Shop",  0   },
    { "Paul",    "Potionary",    '!' },
    { "Fred",    "Food Mart",    '%' },
    { "Greg",    "Gem Store",    '*' },
    { "Aaron",   "Armory",       '[' },
    { "Mark",    "Magic Shop",   '/' },
    { "Richard", "Ring Store",   '=' },
    { "Warren",  "Weapon Shop",  ')' },
    { "Steve",   "Scroll Store", '?' },
};

/* DS:1672: the four orthogonal neighbour offsets, in cell-index units */
static const int dir4[4] = { 1, -1, ROWNO, -ROWNO };

/* ------------------------------------------------------------------------------------------- */
/* small helpers                                                                               */
/* ------------------------------------------------------------------------------------------- */

static int in_levl(int idx) { return idx >= 0 && idx < NCELLS; }

/* cell type with out-of-range cells handled the way the EXE saw them (EXE read raw DS memory) */
static int cell_typ(int idx)
{
    if (idx >= 0 && idx < NCELLS)
        return levl[idx].fl & 7;
    if (idx < 0 && idx >= -24)
        return pre_levl[2 * (idx + 24) + 1] & 7;
    /* Past the end of levl[] the EXE's cell reads (create_room's overlap check for a room reaching
     * y = 23 at x = 79) land on the words stored right after the map: DS:45fe xupstair, DS:4600 xdnstair.
     * Cell index 1840 is the high byte of xupstair's address, 1841 that of xdnstair's (address = 0x379e + 2*idx;
     * 0 when the stair is not set).  Its type bits are nonzero, so such a room is refused.  Verified by
     * comparing level generation with the EXE. */
    if (idx == NCELLS)
        return xupstair ? ((0x379e + 2 * xupstair) >> 8) & 7 : 0;
    if (idx == NCELLS + 1)
        return xdnstair ? ((0x379e + 2 * xdnstair) >> 8) & 7 : 0;
    return 0;
}

static void set_typ(pos_t p, int typ)
{
    levl[p].fl = (unsigned char)((levl[p].fl & 0xf8) | typ);
}

static void make_corr(pos_t p)
{
    if (!in_levl(p))
        return;                     /* GUESS: the EXE would scribble outside levl[]; cannot happen for valid rooms */
    set_typ(p, CT_CORR);
    levl[p].scrsym = G_CORR;
}

/* EXE ff546: first node of a singly linked list (next at +0, pos at +2) whose position is p */
static void *find_by_pos(pos_t p, void *list)
{
    struct gen *g = (struct gen *)list;
    while (g != NULL && g->gpos != p)
        g = g->ngen;
    return g;
}

/* random cell strictly inside room r (EXE open-coded: x first, then y) */
static pos_t somexy(const struct room *r)
{
    int x, y;
    x = rn1(r->hx - r->lx - 1, r->lx + 1);
    y = rn1(r->hy - r->ly - 1, r->ly + 1);
    return XY2POS(x, y);
}

/* EXE fe41c (static in hack.pri.c too): call fn(p) for every cell of the rectangle whose opposite corners are
 * a and b, row by row */
static void for_each_cell(pos_t a, pos_t b, void (*fn)(pos_t))
{
    int ncols = (b - a) / ROWNO + 1;
    pos_t row = a, p;
    do {
        int i;
        p = row;
        for (i = ncols; i != 0; i--) {
            fn(p);
            p += ROWNO;
        }
        row++;
    } while (p < b + ROWNO);
}

/* EXE ef39: video (re)initialisation */
static void scr_init(void)
{
    port_cls();
    scr_x = 0;
    scr_y = 0;
    scr_lasty = 0;
    gv_484a = 0;
    gv_48ca = 0;
    gv_48cc = 0;
}

/* EXE ef73: cursor home */
static void scr_home(void)
{
    scr_x = 0;
    scr_y = 0;
    port_gotoxy(0, 0);
}

/* EXE ef22: cursor to (x,y) */
static void scr_goto(int x, int y)
{
    scr_x = x;
    scr_y = y;
    port_gotoxy(x, y);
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

/* EXE f34e: wait until space / CR / LF is typed (used after --More--) */
static void wait_for_space(void)
{
    int c;
    do {
        c = port_getkey();
    } while (c != ' ' && c != '\r' && c != '\n');
}

/* ------------------------------------------------------------------------------------------- */
/* roomat / list helpers                                                                       */
/* ------------------------------------------------------------------------------------------- */

/* EXE f7af7: the room whose wall rectangle contains cell p, or NULL */
struct room *roomat(pos_t p)
{
    struct room *r;
    pos2xy(p);
    for (r = rooms; r < rooms + MAXROOM; r++) {
        if (r->fl < -1)
            return NULL;            /* terminator written by mklev at rooms[nroom] */
        if (r->lx <= cx && cx <= r->hx && r->ly <= cy && cy <= r->hy)
            return r;
    }
    return NULL;                    /* GUESS: the EXE kept scanning DS past rooms[14] */
}

/* EXE f7b4a: add object o to the list *head at position pos.  With pos == 0 (inventory) or a matching position,
 * try to merge into an existing stack first (merged() = m3 f5766, obj_add_count adds the count). */
void addobj(struct obj *o, struct obj **head, pos_t pos)
{
    struct obj *cur;

    if (*head == NULL) {
        *head = o;
        o->opos = pos;
        o->nobj = NULL;
        return;
    }
    cur = *head;
    for (;;) {
        if (pos == 0 || cur->opos == pos) {
            if (merged(cur, o)) {
                obj_add_count(cur, OBJ_LOW6(o));
                free(o);
                return;
            }
        }
        if (cur->nobj == NULL)
            break;
        cur = cur->nobj;
    }
    cur->nobj = o;
    o->nobj = NULL;
    o->opos = pos;
}

/* EXE f7bde: a lit lamp/torch is put out: clear its lit bit, update light, cancel its burn timer */
void unlight(struct obj *o)
{
    int i;
    o->ofl &= 0xffbf;
    lamp_out();
    for (i = 0; i < NTIMER; i++) {
        if (timers[i].when != 0 && timers[i].arg == (int)(intptr_t)o) {
            timers[i].when = 0;
            return;
        }
    }
}

/* EXE f7c1d: cancel every pending timer that would call losestr ("slow poison") */
void cancel_slow_poison(void)
{
    int i;
    for (i = 0; i < NTIMER; i++) {
        if (timers[i].when != 0 && (void *)timers[i].fn == (void *)losestr)
            timers[i].when = 0;
    }
}

/* EXE f7c55: Manhattan distance between two cells */
int dist_manhattan(pos_t a, pos_t b)
{
    int ax, ay, dx, dy;
    pos2xy(a);
    ax = cx;
    ay = cy;
    pos2xy(b);
    dx = ax < cx ? cx - ax : ax - cx;
    dy = ay < cy ? cy - ay : ay - cy;
    return dx + dy;
}

/* EXE f7cb2: give every monster its move(s) this turn.  The two low bits of mb4 are the speed class:
 * 0,1 = one move, 2 = one move on odd turns only, 3 = two moves. */
void movemon(void)
{
    free_dead_monsters();
    mtmp = fmon;
    while (mtmp != NULL) {
        switch (mtmp->mb4 & 3) {
        case 2:
            if ((moves & 1) != 0)
                dochug();
            break;
        case 3:
            dochug();
            /* fall through */
        case 0:
        case 1:
            dochug();
            break;
        }
        mtmp = mtmp->nmon;
    }
}

/* ------------------------------------------------------------------------------------------- */
/* legacy-name wrappers                                                                        */
/* ------------------------------------------------------------------------------------------- */

/* ------------------------------------------------------------------------------------------- */
/* gold, traps                                                                                 */
/* ------------------------------------------------------------------------------------------- */

/* EXE f729f: add a trap at cell p.  Trap type: rnd(9) once the bottom level has been made (no trapdoor),
 * otherwise rn2(10). */
void mktrap(pos_t p)
{
    int type;
    struct gen *t;

    if (maze_level == 0)
        type = rnd(9);
    else
        type = rn2(10);
    t = alloc(sizeof(struct gen));
    t->gflag = type;
    t->gpos = p;
    t->ngen = ftrap;
    ftrap = t;
}

/* EXE f72ef: add a pile of gold at cell p (amount rnd(dlevel+1)*rnd(20)+1) */
void mkgold(pos_t p)
{
    struct gen *g;
    int a, b;

    g = alloc(sizeof(struct gen));
    g->ngen = gold_list;
    g->gpos = p;
    levl[p].fl |= CF_OBJ;
    a = rnd(dlevel + 1);
    b = rnd(20);
    g->gflag = a * b + 1;
    gold_list = g;
}

/* ------------------------------------------------------------------------------------------- */
/* rooms                                                                                       */
/* ------------------------------------------------------------------------------------------- */

/* EXE f7521: draw one wall column: cell 'first' gets glyph c_first, cells first+1..last_mid get c_mid,
 * and the cell after last_mid gets c_last.  End cells get type t_end, the middle ones t_mid. */
void draw_wall_line(pos_t first, pos_t last_mid, int c_first, int c_last,
                    int t_end, int t_mid, int c_mid)
{
    pos_t p = first, q;

    levl[p].scrsym = (unsigned char)c_first;
    set_typ(p, t_end);
    for (;;) {
        q = p + 1;
        if (last_mid < q)
            break;
        levl[q].scrsym = (unsigned char)c_mid;
        set_typ(q, t_mid);
        p = q;
    }
    levl[q].scrsym = (unsigned char)c_last;
    set_typ(q, t_end);
}

/* EXE f734d: try to build a room whose floor is x lowx..hix, y lowy..hiy (clamped to the map).  Succeeds only
 * if the area plus a 2-cell margin is still solid rock.  Lights the room with probability based on dlevel.
 * Appends to rooms[] via croom, bumps nroom.  Returns 1 on success, 0 if the area is occupied. */
int create_room(int lowx, int hix, int lowy, int hiy)
{
    int height, x, y, n;
    pos_t p;
#ifdef HACK_TESTHOOKS
    { static FILE *crf; static int crinit;
      if (!crinit) { const char *f = getenv("HACK_CRLOG"); crinit = 1; if (f) crf = fopen(f, "w"); }
      if (crf) { int i; fprintf(crf, "%d %d %d %d ", lowx, hix, lowy, hiy);
        for (i = 0; i < NCELLS; i++) fprintf(crf, "%x0", levl[i].fl & 7);
        fprintf(crf, "\n"); fflush(crf); } }
#endif

    if (lowx < 1) lowx = 1;
    if (lowy < 1) lowy = 1;
    if (hix > 77) hix = 77;
    if (hiy > 20) hiy = 20;
    height = hiy + 1 - lowy;

    /* every cell x in lowx-2..hix+2, y in lowy-2..hiy+3 must be stone */
    for (x = lowx - 2; x <= hix + 2; x++)
        for (y = lowy - 2; y <= hiy + 3; y++)
            if (cell_typ(x * ROWNO + y) != CT_STONE)
                return 0;

    if (dlevel / 2 < rn2(14)) {     /* (dlevel >> 1) < rn2(14): lit room, walls included */
        for_each_cell(XY2POS(lowx - 1, lowy - 1), XY2POS(hix + 1, hiy + 1), set_cell_lit);
    }

    /* left wall, floor columns, right wall */
    p = XY2POS(lowx - 1, lowy - 1);
    draw_wall_line(p, p + height, G_TL, G_BL, CT_CORNER, CT_WALL, G_VWALL);
    for (n = hix + 1 - lowx; n != 0; n--) {
        p += ROWNO;
        draw_wall_line(p, p + height, G_HWALL, G_HWALL, CT_WALL, CT_ROOM, G_FLOOR);
    }
    p += ROWNO;
    draw_wall_line(p, p + height, G_TR, G_BR, CT_CORNER, CT_WALL, G_VWALL);

    croom->lx = lowx - 1;
    croom->hx = hix + 1;
    croom->ly = lowy - 1;
    croom->hy = hiy + 1;
    croom++;
    nroom++;
    return 1;
}

/* EXE f64de: make a door in wall cell p.  p must be a straight wall segment (type 2), otherwise it is returned
 * unchanged.  If one of the room's recorded doors is next to p it is reused.  Otherwise the door is recorded in
 * the room's door table (6 slots), made secret with probability 1/(18-dlevel/3), doorless with 1/10 of the
 * rest, else an ordinary door.  If the room already has 6 doors, a ring of corridor is laid around the room
 * and one of its doors is returned at random. */
pos_t dodoor(pos_t p)
{
    struct room *r;
    int k;

    if (!in_levl(p) || (levl[p].fl & 7) != CT_WALL)
        return p;
    r = roomat(p);
    for (k = 0; k < 6; k++) {
        pos_t d = r->w[k];
        if (d != 0 && (p - 1 == d || d == p + 1 || d == p - ROWNO || d == p + ROWNO))
            return d;
        if (r->w[k] == 0)
            break;
    }
    if (k != 6) {
        r->w[k] = p;
        if (rn2(18 - dlevel / 3) == 0) {
            set_typ(p, CT_SDOOR);
        } else if (rn2(10) == 0) {
            set_typ(p, CT_NODOOR);
            levl[p].scrsym = G_CORR;
        } else {
            levl[p].scrsym = G_DOOR;
            set_typ(p, CT_DOOR);
        }
        return p;
    }
    /* door table full: surround the room with corridor */
    if (r->ly != 0) {
        int off = r->ly - 1;
        mkcorr_line(XY2POS(r->lx - 1, 0) + off, XY2POS(r->hx + 1, 0) + off, ROWNO);
    }
    if (r->lx != 0) {
        int col = (r->lx - 1) * ROWNO;
        mkcorr_line(col + r->ly, col + r->hy, 1);
    }
    if (r->hx < 78) {
        int col = (r->hx + 1) * ROWNO;
        mkcorr_line(col + r->ly, col + r->hy, 1);
    }
    if (r->hy < 21) {
        int off = r->hy + 1;
        mkcorr_line(XY2POS(r->lx - 1, 0) + off, XY2POS(r->hx + 1, 0) + off, ROWNO);
    }
    k = rn2(6);
    return r->w[k];
}

/* EXE f66f7: lay corridor cells from a to b (inclusive) in steps of 'step' cells */
void mkcorr_line(pos_t a, pos_t b, int step)
{
    for (; a <= b; a += step)
        make_corr(a);
}

/* EXE f6730: dig a corridor from room a to room b.  Start on a wall of a facing b, end at a wall of b.
 * Returns the cell where digging stopped (a wall/door of some room, a room cell, ...) or -1 on failure
 * (1/50 chance per step, or running off the map). */
pos_t dig_corridor(struct room *a, struct room *b)
{
    int sx, sy, tx, ty, dx, dy, first = 1;
    pos_t p;

    if (a->hx < b->lx) {            /* b is to the right */
        sx = a->hx;
        sy = rn1(a->hy - a->ly - 1, a->ly + 1);
        dy = 0;
        tx = b->lx;
        dx = 1;
        ty = rn1(b->hy - b->ly - 1, b->ly + 1);
    } else if (b->hy < a->ly) {     /* b is above */
        sx = rn1(a->hx - a->lx - 1, a->lx + 1);
        sy = a->ly;
        dx = 0;
        dy = -1;
        tx = rn1(b->hx - b->lx - 1, b->lx + 1);
        ty = b->hy;
    } else if (b->hx < a->lx) {     /* b is to the left */
        sx = a->lx;
        sy = rn1(a->hy - a->ly - 1, a->ly + 1);
        dx = -1;
        dy = 0;
        tx = b->hx;
        ty = rn1(b->hy - b->ly - 1, b->ly + 1);
    } else {                        /* b is below */
        sx = rn1(a->hx - a->lx - 1, a->lx + 1);
        sy = a->hy;
        dx = 0;
        dy = 1;
        tx = rn1(b->hx - b->lx - 1, b->lx + 1);
        ty = b->ly;
    }

    p = dodoor(XY2POS(sx, sy));
    pos2xy(p);
    sx = cx;
    sy = cy;

    for (;;) {
        int k, ddx, ddy;

        if (rn2(50) == 0)
            return -1;
        sx += dx;
        sy += dy;
        p = sx * ROWNO + sy;
        if (!in_levl(p))
            return -1;              /* GUESS: the EXE would write outside the map; this never happens in practice */

        switch (levl[p].fl & 7) {
        case CT_STONE: {
            int nbr = 0;
            make_corr(p);
            first = 0;
            for (k = 0; k < 4; k++)
                if (cell_typ(p + dir4[k]) > 2)
                    nbr++;
            if (nbr > 1)
                return p;
            break;
        }
        case CT_CORNER:
            /* ran into a room corner: slip round it along the wall */
            if (dx == 0) {
                if (cell_typ(p + dy + ROWNO) == CT_ROOM)
                    p += ROWNO - dy;
                else
                    p += -ROWNO - dy;
            } else {
                if (cell_typ(p + dx * ROWNO + 1) == CT_ROOM)
                    p += -dx * ROWNO + 1;
                else
                    p += -dx * ROWNO - 1;
            }
            make_corr(p);
            p += dx * ROWNO + dy;
            dodoor(p);
            return p;
        case CT_WALL:
            dodoor(p);
            return p;
        case CT_SDOOR:
        case CT_DOOR:
        case CT_NODOOR:
            return p;
        case CT_CORR:
            if (!first)
                return p;
            break;
        default:                    /* CT_ROOM */
            return p;
        }

        /* steer towards the target: turn when the other axis is now farther away */
        ddx = sx < tx ? tx - sx : sx - tx;
        ddy = sy < ty ? ty - sy : sy - ty;
        if (dy == 0) {
            if (ddx < ddy) {
                dy = (ty < sy) ? -1 : 1;
                dx = 0;
            }
        } else if (ddy < ddx) {
            dx = (tx < sx) ? -1 : 1;
            dy = 0;
        }
    }
}

/* EXE f6c74: pick a random member (room index) of the room set given as a bit mask */
int pick_set_member(unsigned long mask)
{
    int n = 0, k, bit;

    for (bit = 0; bit < 32; bit++)
        if (mask & (1UL << bit))
            n++;
    k = rn2(n);
    for (bit = 0; bit < 32; bit++) {
        if ((mask & (1UL << bit)) != 0) {
            if (k == 0)
                break;
            k--;
        }
    }
    return bit;
}

/* EXE f6d05: follow corridors from cell p (coming from 'from') until a door leads into a room other than
 * 'avoid'; returns that room or NULL.  CF_MARK marks cells on the current search path. */
struct room *find_room_via_corridor(pos_t p, struct room *avoid, pos_t from)
{
    pos_t doors[5], corrs[5];
    int nd, nc;

    for (;;) {
        int k;
        nd = 0;
        nc = 0;
        for (k = 0; k < 4; k++) {
            pos_t c = p + dir4[k];
            if (in_levl(c) && c != from && (levl[c].fl & CF_MARK) == 0) {
                int t = levl[c].fl & 7;
                if (t == CT_DOOR || t == CT_SDOOR || t == CT_NODOOR)
                    doors[nd++] = c;
                else if (t == CT_CORR)
                    corrs[nc++] = c;
            }
        }
        while (nd > 0) {
            struct room *r = roomat(doors[--nd]);
            if (r != avoid)
                return r;
        }
        from = p;
        if (nc != 1)
            break;
        p = corrs[0];
    }
    if (nc == 0)
        return NULL;
    levl[p].fl |= CF_MARK;
    while (nc > 0) {
        struct room *r = find_room_via_corridor(corrs[--nc], avoid, p);
        if (r != NULL) {
            levl[p].fl &= ~CF_MARK;
            return r;
        }
    }
    levl[p].fl &= ~CF_MARK;
    return NULL;
}

/* EXE f6abc: connect all rooms.  Each room starts in its own set (bit mask); repeatedly dig a corridor between
 * two random rooms of two different sets and merge the sets of the rooms actually reached, until one set
 * remains. */
void join_rooms(void)
{
    unsigned long set[MAXROOM + 2];
    int nsets = nroom, i;

    for (i = 0; i < nroom; i++)
        set[i] = 1UL << i;
    set[nroom] = 0;

    for (;;) {
        int ia, ib, ra, rb, rindex, j;
        struct room *room_a, *room_b, *reached = NULL;
        pos_t end;

        do {
            do {
                ia = rn2(nsets);
                ib = rn2(nsets);
            } while (ia == ib);
            ra = pick_set_member(set[ia]);
            rb = pick_set_member(set[ib]);
            room_a = &rooms[ra];
            room_b = &rooms[rb];
            end = dig_corridor(room_a, room_b);
        } while (end < 0 ||
                 ((reached = roomat(end)) == NULL &&
                  (reached = find_room_via_corridor(end, room_a, -1)) == NULL));

        rindex = (int)(reached - rooms);
        for (j = 0; set[j] != 0; j++)
            if (set[j] & (1UL << rindex))
                break;
        if (ia != j) {
            set[ia] |= set[j];
            set[j] = set[nsets - 1];
            set[nsets - 1] = 0;
            nsets--;
            if (nsets == 1)
                return;
        }
    }
}

/* EXE f758c: turn a random single-door room (not the one with stairs) into a shop with a shopkeeper at the
 * door, stocked with objects of the shop's class on every cell except the entrance row/column. */
void mkshop(void)
{
    struct room *up_room = roomat(xupstair);
    struct room *dn_room = roomat(xdnstair);
    struct room *r;
    pos_t door, first, last;
    int kind;

    for (r = rooms;; r++) {
        if (r->fl < 0)
            return;
        if (r != up_room && r != dn_room && r->w[1] == 0)
            break;
    }
    door = r->w[0];
    r->fl = 1;

    makemon(&mon_extra[1]);         /* shopkeeper template (DS:264c) */
    fmon->mb5 = (unsigned char)((fmon->mb5 & 0xf3) | 8);
    fmon->mpos = door;
    shop_door = door;
    shopkeeper = fmon;
    shop_room = r;

    first = XY2POS(r->lx + 1, r->ly + 1);       /* top-left floor cell */
    last = XY2POS(r->hx - 1, r->hy - 1);        /* bottom-right floor cell */
    if (cell_typ(door + ROWNO) == CT_ROOM)
        first += ROWNO;             /* door in the left wall: keep the entrance column free */
    else if (cell_typ(door - ROWNO) == CT_ROOM)
        last -= ROWNO;              /* door in the right wall */
    else if (cell_typ(door + 1) == CT_ROOM)
        first += 1;                 /* door in the top wall */
    else
        last -= 1;                  /* door in the bottom wall */

    if (rn2(3) == 0)
        kind = rnd(8);
    else
        kind = 0;
    shk_name = shop_tab[kind].keeper;
    obj_class_sel = shop_tab[kind].oclass;
    shk_type = shop_tab[kind].type;
    for_each_cell(first, last, put_gold_at);  /* mkobj_at (m9 calls it put_gold_at) on every cell */
    obj_class_sel = 0;
}

/* ------------------------------------------------------------------------------------------- */
/* the bottom level                                                                            */
/* ------------------------------------------------------------------------------------------- */

/* random maze node: x odd 1..73, y even 0..14 (EXE open-coded 0x37cc + 0x5c*rn2(37) + 4*rn2(8)) */
static pos_t maze_node(void)
{
    int a, b;
    a = rn2(37);
    b = rn2(8);
    return ROWNO + 2 * ROWNO * a + 2 * b;
}

/* number of maze neighbours (2 cells away) of cell p that are still unvisited; optionally lists the offsets */
static int maze_unvisited(pos_t p, int *offs)
{
    int k, n = 0;
    for (k = 0; k < 4; k++) {
        pos_t c = p + dir4[k] * 2;
        if (in_levl(c) && (levl[c].fl & CF_MARK) != 0) {
            if (offs != NULL)
                offs[n] = dir4[k];
            n++;
        }
    }
    return n;
}

/* EXE f6e3a: the bottom level: a maze of corridors (no rooms) with objects, monsters, gold, traps, an up
 * staircase, and a guard carrying the Amulet */
void makemaz(void)
{
    enum { STKMAX = 200 };
    pos_t stack[STKMAX];
    int sp, i, j, n, offs[4], dir;
    pos_t cur, p = 0;
    struct obj *amulet;

    /* every odd column / even row cell becomes an unvisited corridor node */
    for (i = 0; i < 39; i++) {
        for (j = 0; j < 11; j++) {
            pos_t c = ROWNO + 2 * ROWNO * i + 2 * j;
            set_typ(c, CT_CORR);
            levl[c].scrsym = G_CORR;
            levl[c].fl |= CF_MARK;
        }
    }

    /* randomised depth-first carving */
    cur = maze_node();
    stack[0] = cur;
    sp = 1;
    while (sp > 0) {
        n = maze_unvisited(cur, offs);
        if (n == 1) {
            dir = offs[0];
        } else if (n == 0) {
            cur = stack[sp - 1];
            dir = 0;
            sp--;
        } else {
            dir = offs[rn2(n)];
            stack[sp++] = cur;
            if (sp > STKMAX - 1) {
                /* stack full: drop entries that have no unvisited neighbour left */
                for (i = 0; i < sp; i++) {
                    if (maze_unvisited(stack[i], NULL) == 0) {
                        sp--;
                        stack[i] = stack[sp];
                    }
                }
                if (sp >= STKMAX)
                    sp = STKMAX - 1;    /* GUESS: the EXE would overflow its stack frame here */
            }
        }
        if (dir != 0) {
            cur += dir;
            make_corr(cur);
            cur += dir;
            levl[cur].fl &= (unsigned char)~CF_MARK;
        }
    }

    xdnstair = 0;

    for (n = rn1(20, 11); n != 0; n--) {
        do {
            p = maze_node();
        } while (levl[p].scrsym != G_CORR);
        put_gold_at(p);             /* = mkobj_at(p) */
    }
    for (n = rn1(25, 12); n != 0; n--) {
        do {
            makemon(NULL);
        } while (fmon->mpos != 0);
        do {
            p = maze_node();
        } while (find_by_pos(p, fmon) != NULL);
        fmon->mpos = p;
        fmon->mb5 = (unsigned char)((fmon->mb5 & 0xfc) | 2);
    }
    for (n = rn1(10, 7); n != 0; n--) {
        do {
            p = maze_node();
        } while (find_by_pos(p, (struct obj *)gold_list) != NULL);
        mkgold(p);
    }
    for (n = rn1(30, 10); n != 0; n--) {
        do {
            p = maze_node();
        } while (find_by_pos(p, ftrap) != NULL);
        mktrap(p);
    }
    do {
        xupstair = maze_node();
    } while (find_by_pos(xupstair, ftrap) != NULL);
    levl[xupstair].scrsym = '<';

    /* the guard (template DS:2662) is placed on the last trap cell chosen above (EXE reuses that variable) and
     * carries an object of class '"' (the Amulet) with enchantment 2..4 */
    makemon(&mon_extra[2]);
    fmon->mpos = p;
    fmon->mb5 = (unsigned char)((fmon->mb5 & 0xfc) | 2);
    amulet = alloc(sizeof(struct obj));
    amulet->nobj = (fmon)->minvent;
    (fmon)->minvent = amulet;
    amulet->opos = 0;
    amulet->otyp = 0;
    amulet->olet = '"';
    amulet->ofl = 1;
    amulet->ofl &= 0x3ff;
    amulet->ofl |= (unsigned short)(rn1(3, 2) << 10);
}

/* ------------------------------------------------------------------------------------------- */
/* mklev                                                                                       */
/* ------------------------------------------------------------------------------------------- */

/* EXE f5f55: make a new level */
void mklev(void)
{
    int x, y, step_x, step_y, free_area;
    pos_t p;

    shop_door = 0;
    shop_room = NULL;
    shopkeeper = NULL;
    gv_4772 = 0;
    nroom = 0;
    u_pos = 0;

    for (croom = rooms; croom < rooms + MAXROOM; croom++) {
        int k;
        for (k = 0; k < 6; k++)
            croom->w[k] = 0;
        croom->w[6] = 0;
        croom->fl = 0;
    }
    for (p = 0; p < NCELLS; p++) {
        levl[p].scrsym = 0;
        levl[p].fl = 0;
    }

    if (maze_level == dlevel) {
        maze_level = 0;
        makemaz();
        return;
    }

    croom = rooms;
    while (nroom < 6) {
        step_x = 0;
        for (y = rnd(3), step_y = 0; y < 16; y += step_y) {
            for (x = rnd(3); x < 70; x += step_x) {
                y += rn1(5, -2);
                if (y < 3)
                    y = 3;
                else if (y > 17)
                    y = 17;
                if ((levl[x * ROWNO + y].fl & 7) == CT_STONE) {
                    int hix = rn1(10, x + 2);
                    int hiy = rn1(4, y + 2);
                    if (create_room(x, hix, y, hiy) && nroom > 13)
                        goto rooms_done;
                }
                step_x = rn1(2, 7);
            }
            step_y = rn1(2, 3);
        }
    }
    for (y = 21, step_y = 0; y > 3; y -= step_y) {
        for (x = 77; x > 3; x -= step_x) {
            int w = rn1(10, 2);
            int lowx = x - w;
            int h = rn1(4, 2);
            if (create_room(lowx, x, y - h, y) && nroom > 13)
                goto rooms_done;
            step_x = rn1(2, 7);
        }
        step_y = rn1(2, 3);
    }
rooms_done:
    rooms[nroom].fl = -200;         /* terminator */
    join_rooms();

    /* down stairs */
    croom = &rooms[rn2(nroom)];
    p = somexy(croom);
    levl[p].scrsym = '>';
    troom = croom;
    xdnstair = p;
    /* up stairs, in a different room */
    do {
        croom = &rooms[rn2(nroom)];
    } while (croom == troom);
    p = somexy(croom);
    levl[p].scrsym = '<';
    xupstair = p;

    if (rn2(3) == 0)
        mkshop();

    for (croom = rooms; croom->fl >= 0; croom++) {
        int roll;

        if (croom->fl == 1)         /* shop: already stocked */
            continue;
        free_area = (croom->hx - croom->lx - 2) * (croom->hy - croom->ly - 2);
        gv_166a = free_area;
        if (croom == roomat(xupstair) || croom == roomat(xdnstair)) {
            free_area--;
        } else if (rn2(35 - dlevel) == 0) {
            if (croom->w[1] == 0 && rn2(3) != 0)
                croom->fl = 2;
            else
                croom->fl = rn1(9, 3);
        }

        /* objects: 1/3, then 1/5 chance of each further one */
        roll = rn2(3);
        while (roll == 0) {
            do {
                p = somexy(croom);
            } while (p == xupstair);
            put_gold_at(p);
            roll = rn2(5);
        }
        /* gold */
        roll = rn2(3);
        if (roll == 0) {
            do {
                p = somexy(croom);
            } while (p == xupstair);
            mkgold(p);
        }
        /* monsters */
        roll = rn2(3);
        if (roll == 0 && free_area != 0) {
            do {
                do {
                    makemon(NULL);
                } while (fmon->mpos != 0);
                do {
                    do {
                        p = somexy(croom);
                    } while (xupstair == p);
                } while (find_by_pos(p, fmon->nmon) != NULL);
                fmon->mb5 = (unsigned char)((fmon->mb5 & 0xfc) | 2);
                fmon->mpos = p;
                free_area--;
            } while (free_area != 0 && rn2(5) == 0);
        }
        /* traps */
        while (free_area != 0 && rn2(8 - dlevel / 6) == 0) {
            do {
                do {
                    p = somexy(croom);
                } while (xdnstair == p);
            } while (p == xupstair || find_by_pos(p, ftrap) != NULL);
            mktrap(p);
            free_area--;
        }
        gv_166a = free_area;
    }
}

/* ------------------------------------------------------------------------------------------- */
/* main                                                                                        */
/* ------------------------------------------------------------------------------------------- */

/* EXE f76f6 -- the original main(): parse HACK=, start or restore a game, then run the turn loop forever */
int main_loop(void)
{
    char optbuf[256];
    const char *env;
    char *opt;
    int i;

    randomize();
    opt_list = 1;
    opt_clear = 1;
    opt_take = 1;

    env = port_getenv(HACK_ENVVAR);
    if (env != NULL) {
        strncpy(optbuf, env, sizeof optbuf - 1);
        optbuf[sizeof optbuf - 1] = '\0';
        opt = optbuf;
    } else {
        opt = NULL;
    }
    while (opt != NULL) {
        char *comma = strchr(opt, ',');
        char *next = NULL;
        if (comma != NULL) {
            next = comma + 1;
            *comma = '\0';
        }
        doset1(opt);
        opt = next;
    }

    if (lib_check_savefile() == 0) {
        doredraw();                 /* restored an old game: just repaint */
    } else {
        int strength;

        delete_levelfiles();
        maze_level = rn1(6, 25);
#ifdef HACK_FUZZ                    /* test builds only: start on a deeper level (HACK_FUZZ_LEVEL) */
        if (getenv("HACK_FUZZ_LEVEL") != NULL)
            dlevel = atoi(getenv("HACK_FUZZ_LEVEL"));
#endif
        mklev();
        shuffle(wand_app_p, 18);
        shuffle(potion_app_p, 18);
        shuffle(ring_app_p, 18);
        shuffle(scroll_app_p, 18);
        u_lev = 1;
        u_hpmax = 12;
        u_hp = 12;
#ifdef HACK_FUZZ                    /* test builds only: survive long enough to reach more code */
        if (getenv("HACK_FUZZ_HP") != NULL)
            u_hp = u_hpmax = atoi(getenv("HACK_FUZZ_HP"));
#endif
        if (rn2(20) == 0)
            strength = rn1(6, 12);
        else
            strength = 14;
        u_strmax = strength;
        u_str = strength;
        setup_you();
        u_pos = xupstair;
        u_room = roomat(u_pos);
        u_oldx = cx;                /* roomat() left the coordinates of u_pos in cx,cy */
        u_oldy = cy;
        vision_on();
        redraw_flags = 1;
        startshop();
        scr_init();
    }

    for (;;) {
        for (;;) {
            if (u_moving != 0) {
                int fast = u_fast;

                moves++;
                if (fast == 0 || (moves % 2) == 0) {
                    movemon();
                    if (rn2(u_aggravate == 0 ? 60 : 30) == 0) {
                        do {
                            makemon(NULL);
                        } while (fmon->mpos != 0);
                        rloc(fmon);
                    }
                }
                if (u_hallu != 0 && rn2(95) == 0)
                    tele();
                if (u_searching != 0)
                    dosearch();

                /* timers */
                for (i = 0; i < NTIMER; i++) {
                    struct timer *t = &timers[i];
                    if (t->when == moves) {
                        t->when = 0;
                        if (t->flagp != NULL)
                            *t->flagp = 0;
                        if (t->fn != NULL)
                            (*t->fn)(t->arg);
                        if (t->msg != NULL) {
                            nomul(0);
                            pline(t->msg);
                        }
                    }
                }

                if (u_hp < 1) {
                    struct obj *o, *next;

                    pline("You die...");
                    if (msg_state != 2) {
                        pline("--More--");
                        scr_sync();
                        wait_for_space();
                        msg_state = 2;
                    }
                    if (u_lifesaved == 0)
                        done("died");
                    u_hp = rnd(4);

                    /* a worn ring of life saving (type 9) is used up; both rings come off */
                    o = uleft;
                    if (o != NULL) {
                        uleft = NULL;
                        ringoff_effects(o);
                        if (o->otyp == 9) {
                            useup(o);
                            u_hp += u_hpmax / 3;
                        }
                    }
                    o = uright;
                    if (o != NULL) {
                        uright = NULL;
                        ringoff_effects(o);
                        if (o->otyp == 9) {
                            useup(o);
                            u_hp += u_hpmax / 3;
                        }
                    }

                    /* everything you carry is dropped here (or goes to what is holding you) */
                    for (o = invent; o != NULL; o = next) {
                        next = o->nobj;
                        if ((o->ofl & 0x80) != 0)
                            subfrombill(o);
                        if ((o->ofl & 0x40) != 0)
                            unlight(o);
                        if (u_swallowed == 0) {
                            addobj(o, &floor_objs, u_pos);
                        } else {
                            struct obj *loot = (u_stuck)->minvent;
                            addobj(o, &loot, 0);
                            (u_stuck)->minvent = loot;
                        }
                    }
                    u_wtcur = 0;
                    redraw_flags |= 0x24;
                    invent = NULL;
                    uarms = NULL;
                    uarm = NULL;
                    uwep = NULL;
                    u_ac = 0;
                    tele();
                }
            }

            if (gv_48a0 != 0 && key_pending >= 0)
                flush_dirty();
            if (multi != 0)
                break;
            if (key_pending >= 0)
                flush_dirty();
            if (redraw_flags != 0)
                bot();
            if (msg_state != 0) {
                if (msg_state == 1) {
                    scr_home();
                    scr_sync();
                    gv_48cc = 0;
                    gv_48ca = 0;
                    msg_state = 0;
                } else {
                    msg_state = 1;
                    gv_48c8 = (gv_48c8 == 0);
                }
                if (gv_34ca < scr_lasty) {
                    scr_goto(gv_34ca, 0);
                    scr_sync();
                }
            }
            rhack();                /* read and execute one command */
        }

        /* multi != 0: helpless (negative) or repeating a command (positive) */
        if (multi < 0) {
            multi++;
            if (multi == 0) {
                pline("You can move again.");
                u_moving = 0;
            }
        } else if (u_run == 0 || multi < 0x50) {
            multi--;
            if (multi == 0)
                u_moving = 0;
            else
                rhack();
        } else {
            rhack();
        }
    }
}

/* the C entry point; the EXE's _start (f0002) called f76f6 directly */
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    port_init();
    return main_loop();
}
