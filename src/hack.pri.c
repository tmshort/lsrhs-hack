/* hack.pri.c -- module m9: status line, top-line messages (pline), dirty-rectangle
 * screen bookkeeping, lamp / room-lighting vision helpers, search, and the shop
 * bill code (pay, add/remove bill entries, selling, prices).
 *
 * Reconstructed from HACK.EXE code offsets 0xd8b5..0xef22 (Lattice C 2.1, small model).
 * Every function carries an `EXE f<addr>` comment.
 *
 * Conventions used below
 *   - A map position is a pos_t (index into levl[]); the EXE passes the DS address of
 *     the 2-byte cell.  Neighbour offsets in the EXE are +-0x2e (one column, = +-ROWNO
 *     cells) and +-2 (one row, = +-1 cell).  The 3x3 square around p is (p-24 .. p+24).
 *   - Cell flag byte (levl[p].fl), as seen in this module and in the m8 display code:
 *       0x07 type: 0 blank, 1 wall corner, 2/3 wall (3 = secret door), 4 door,
 *                  5/6 corridor, 7 room floor
 *       0x08 "seen" (glyph shown)        0x10 lit room cell
 *       0x20 can see now                 0x40 glyph changed, needs redraw (dirty)
 *       0x80 gold lies here (set by put_gold_at) / redisplay pending
 *   - Dirty rectangle of changed cells: gv_34fa=lo x, gv_34fc=hi x (-1 = clean),
 *     gv_34fe=lo y, gv_3500=hi y.
 *   - Screen row 0 is the message line, row 24 (0x18) the status line.  The EXE keeps a
 *     shadow cursor in scr_x/scr_y (DS:48c2/48c4) that only gotoxy/home set; writers
 *     adjust scr_x by hand.  The small static scr_* helpers below reproduce that.
 */
#include "hack.h"
#include "port.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef void (*cellfn)(pos_t);   /* per-cell callback used inside this module */

/* ------------------------------------------------------------------ constants/tables */
#define MSGLEN_MAX   0x45        /* messages are cut to 69 characters */
#define MSG_COLS     0x46        /* a message fits if col + len < 70 */
#define STATUS_ROW   0x18
#define OFL_UNPAID   0x80        /* obj.ofl bit: object is on the shop bill / marked */
#define GFLAG_SEEN   0x100       /* trap.gflag bit: trap discovered */

#define CF_TYPE      0x07
#define CF_SEEN      0x08
#define CF_LIT       0x10
#define CF_CANSEE    0x20
#define CF_NEW       0x40
#define CF_GOLD      0x80

/* shopkeeper "mood": 2-bit field at bits 2..3 of monst byte +5 (mb5).  0 = angry (charges +1/3,
 * must be calmed with gold), 2 = calm.  GUESS for the name; behaviour is exact. */
#define SHK_MOOD(m)       (((m)->mb5 & 0x0c) >> 2)
#define SHK_SET_CALM(m)   ((m)->mb5 = (unsigned char)(((m)->mb5 & 0xf3) | 8))
#define SHK_SET_ANGRY(m)  ((m)->mb5 = (unsigned char)((m)->mb5 & 0xf3))
#define SHK_GOLD(m)       ((m)->mw1c)    /* shopkeeper's cash: monst +0x1c */

/* aliases for the DS globals declared in hack.h under placeholder names */
#define dirty_lx    gv_34fa
#define dirty_hx    gv_34fc
#define dirty_ly    gv_34fe
#define dirty_hy    gv_3500
#define u_str       gv_488a          /* strength shown in the status line */
#define u_exp       gv_487e          /* experience points shown in the status line */
#define u_blind     gv_48a4          /* nonzero while blind */
#define u_lamps     gv_4884          /* number of lit lamps carried (light radius 1) */
#define topl_state  gv_484a          /* 0 idle, 1 text shown, 2 --More-- pending, 3 line in use */
#define topl_col    gv_34ca          /* column after the last message written */
#define topl_cur    gv_48c8          /* index (0/1) of the current top-line buffer */
#define shop_debt   gv_4772          /* shopper's "grudge"/surcharge counter, -1 = robbed */
#define in_shop     gv_4892          /* player is in a shop */

static const char more_str[] = "--More--";                       /* DS:4e8e */
static const char hunger_name_ok[] = "        ";                 /* DS:34ce */
static const char *const hunger_text[4] = {                      /* DS:34f2 */
    hunger_name_ok, "Hungry  ", "Weak    ", "Fainting"
};
static const char yn_keys[] = "NnYy";                            /* DS:4f35 */

/* object price tables (DS:0c90 weapons, DS:1bc4 armor, DS:377d amulets) */
static const short weapon_cost[28] = {
    6, 4, 4, 3, 6, 6, 6, 8, 10, 4, 6, 4, 6, 4, 6, 6, 6, 2, 6, 4, 4, 12, 6, 3, 8, 6, 6, 6
};
static const short armor_cost[11] = { 1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 66 };
static const short amulet_cost[7] = { 20000, 100, 20, 10, 70, 5, 10 };

/* two top-line history buffers (DS:3560, 0x5a bytes each in the EXE) and per-buffer end column
 * (DS:48ca/48cc) */
static char toplines[2][0x5a + 0x40];
static char *topl_ptr;                    /* DS:34c8: start of the text of the newest message part */

static int *topl_end(int which) { return which ? &gv_48cc : &gv_48ca; }

/* ------------------------------------------------------------------ screen shadow-cursor helpers */
/* EXE f ef22 scr_gotoxy */
static void scr_gotoxy(int x, int y) { scr_x = x; scr_y = y; port_gotoxy(x, y); }
/* EXE f ef73 scr_home */
static void scr_home(void) { scr_x = 0; scr_y = 0; port_gotoxy(0, 0); }
/* EXE f ef86: blank to end of line; remembers the longest row-0 text */
static void scr_clreol(void)
{
    if (80 - scr_x != 0) {
        port_clreol();
        if (scr_y == 0)
            scr_lasty = scr_x;
    }
}
/* EXE f ef39: clear screen and reset the message-line state */
static void scr_clear(void)
{
    port_cls();
    scr_x = scr_y = scr_lasty = 0;
    topl_state = 0;
    gv_48ca = gv_48cc = 0;
}
/* EXE f0127: formatted write at the cursor (does not move the shadow cursor) */
static void scr_printf(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    port_puts(buf);
}

/* ------------------------------------------------------------------ list / room helpers */
/* EXE f546 over fmon */
static struct monst *find_mon_at(pos_t p)
{
    struct monst *m;
    for (m = fmon; m; m = m->nmon)
        if (m->mpos == p)
            return m;
    return NULL;
}
/* EXE f546 over ftrap */
static struct gen *find_trap_at(pos_t p)
{
    struct gen *g;
    for (g = ftrap; g; g = g->ngen)
        if (g->gpos == p)
            return g;
    return NULL;
}
/* shop_room is the shop's room (hack.h types it as a monster pointer) */
static struct bill *bill_head(void) { return (struct bill *)gv_477e; }
static void set_bill_head(struct bill *b) { gv_477e = (struct obj *)b; }

/* signed 6-bit enchantment (arithmetic shift of the 16-bit word, as the EXE does) */
static int obj_spe(const struct obj *o) { return ((short)o->ofl) >> 10; }

/* ------------------------------------------------------------------ calls into m8 (display layer) */
static void c_fix_new(pos_t p);

/* =====================================================================================
 * EXE f e41c: apply fn to every cell of the rectangle whose corners are p1 (low x,low y) and
 * p2 (high x,high y).  Columns are stepped by ROWNO, rows by 1.
 * ===================================================================================== */
static void for_each_cell(pos_t p1, pos_t p2, cellfn fn)
{
    int ncols, i;
    pos_t q;

    if (p2 < p1)          /* EXE would spin ~64K times through memory; never happens in play */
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

/* apply fn over the bounding box of room r */
static void for_each_room_cell(const struct room *r, cellfn fn)
{
    for_each_cell(XY2POS(r->lx, r->ly), XY2POS(r->hx, r->hy), fn);
}

/* =====================================================================================
 * bot -- status line               EXE f d8b5
 * redraw_flags: 1 = whole line, 2 gold, 4 hp, 8 hpmax, 0x10 str, 0x20 ac, 0x40 level,
 * 0x80 exp points, 0x100 hunger word.
 * ===================================================================================== */
void bot(void)
{
    if (redraw_flags & 1) {
        int hpdigits = (u_hpmax < 10) ? 0 : (u_hpmax < 100) ? 1 : 2;

        scr_gotoxy(0, STATUS_ROW);
        /* the 4-blank string at DS:3545 is advanced so that "Ac" stays in a fixed column */
        scr_printf("Level %-2d  Gold %-5u  Hp %3d(%d)%sAc %-2d  Str %-2d  Exp %2d/%-5u",
                   dlevel, u_gold, u_hp, u_hpmax, &"    "[hpdigits], u_ac, u_str, u_lev, u_exp);
        if (gv_4896 == 0) {
            scr_x = 0x3e;
        } else {
            port_puts("    ");
            port_puts(hunger_text[gv_4896]);
            scr_x = 0x4a;
        }
        redraw_flags = 0;
        return;
    }
    if (redraw_flags & 2) {
        scr_gotoxy(0xf, STATUS_ROW);
        scr_printf("%-5u", u_gold);
        scr_x += 5;
    }
    if (redraw_flags & 4) {
        scr_gotoxy(0x19, STATUS_ROW);
        scr_printf("%3d", u_hp);
        scr_x += 3;
    }
    if (redraw_flags & 8) {
        scr_gotoxy(0x1d, STATUS_ROW);
        scr_printf("%d)", u_hpmax);
        if (u_hpmax < 100)
            port_putch(' ');
        scr_x += (u_hpmax < 10) ? 3 : 4;
    }
    if (redraw_flags & 0x20) {
        scr_gotoxy(0x26, STATUS_ROW);
        scr_printf("%-2d", u_ac);
        scr_x += 2;
    }
    if (redraw_flags & 0x10) {
        scr_gotoxy(0x2e, STATUS_ROW);
        scr_printf("%-2d", u_str);
        scr_x += 2;
    }
    if (redraw_flags & 0x40) {
        scr_gotoxy(0x36, STATUS_ROW);
        scr_printf("%2d", u_lev);
        scr_x += 2;
    }
    if (redraw_flags & 0x80) {
        scr_gotoxy(0x39, STATUS_ROW);
        scr_printf("%-5u", (unsigned)u_exp);
        scr_x += 5;
    }
    if (redraw_flags & 0x100) {
        scr_gotoxy(0x42, STATUS_ROW);
        port_puts(hunger_text[gv_4896]);
        scr_x += 8;
    }
    redraw_flags = 0;
}

/* EXE f dab9: commit the dirty rectangle without drawing (clear the "new" marks), reset it.
 * Note the EXE leaves hx/hy at 0 (not -1) afterwards; the next d7cb flush resets them. */
void clear_dirty_rect(void)
{
    for_each_cell(XY2POS(dirty_lx, dirty_ly), XY2POS(dirty_hx, dirty_hy), c_fix_new);
    dirty_lx = 0x50;
    dirty_ly = 0x17;
    dirty_hx = 0;
    dirty_hy = 0;
}

/* =====================================================================================
 * topl_overlay -- EXE f dd8a.  Rewrite the top line so that only the characters that
 * differ from what is already displayed (old) are output.  col = column of old[0].
 * ===================================================================================== */
static void topl_overlay(const char *old, const char *new_, int col)
{
    for (;;) {
        while (*new_ && *old && *new_ == *old) {
            new_++;
            old++;
            col++;
        }
        scr_gotoxy(col, 0);
        if (*new_ == '\0')
            return;
        if (*old == '\0') {
            port_puts(new_);
            scr_x += (int)strlen(new_);
            return;
        }
        while (*new_ && *old && *new_ != *old) {
            port_putch((unsigned char)*new_);
            new_++;
            old++;
            scr_x++;
        }
        if (*new_ == '\0')
            return;
        if (*old == '\0') {
            port_puts(new_);
            scr_x += (int)strlen(new_);
            return;
        }
        col = scr_x;       /* tail-recursive call dd8a(old, new, scr_x) */
    }
}

/* =====================================================================================
 * pline -- print a message on the top line, with --More-- handling.   EXE f db10
 * fmt NULL re-shows the previous message.  Output longer than 69 chars is cut.
 * ===================================================================================== */
void pline(const char *fmt, ...)
{
    char fbuf[120], msg[0x80];
    int other = (topl_cur == 0);       /* index of the older buffer (local_7e) */
    int append = 0;                    /* bVar4: message fits after the current one */
    int is_more = 0;
    const char *src;
    int len;

    if (fmt == NULL) {
        src = toplines[other];
    } else {
        is_more = (fmt == more_str);
        if (strchr(fmt, '%') != NULL) {
            va_list ap;
            va_start(ap, fmt);
            vsnprintf(fbuf, sizeof fbuf, fmt, ap);
            va_end(ap);
            src = fbuf;
        } else {
            src = fmt;
        }
    }
    strncpy(msg, src, sizeof msg - 1);
    msg[sizeof msg - 1] = '\0';
    if (strlen(msg) > MSGLEN_MAX)
        msg[MSGLEN_MAX] = '\0';
    len = (int)strlen(msg);

    if (u_pos != 0)            /* "player cell pointer != NULL" */
        show_you();
    if (dirty_hx > -1)
        flush_dirty();
    if (redraw_flags != 0)
        bot();

    if (topl_state == 3) {
        if (topl_col + len < MSG_COLS || is_more) {
            append = 1;
        } else {
            scr_gotoxy(topl_col, 0);
            port_puts(more_str);
            strcat(topl_ptr, more_str);
            scr_x += 8;
            *topl_end(topl_cur) += 8;
            scr_clreol();
            {                  /* wait for space / CR / LF (EXE f34e) */
                int c;
                do {
                    c = port_getkey();
                } while (c != ' ' && c != '\r' && c != '\n' && c != -1);
            }
            topl_cur = other;
            other = (other == 0);
        }
    } else if (topl_state == 2) {
        topl_cur = other;
        other = (other == 0);
    }

    if (append) {
        int col;
        char *e;

        scr_gotoxy(topl_col, 0);
        port_puts("  ");
        col = scr_x;
        scr_x = col + 2;
        if (topl_state == 0 || *topl_end(other) < col + 2) {
            port_puts(msg);
            scr_x += len;
        } else {
            const char *old = toplines[other];
            int olen = (int)strlen(old);
            topl_overlay(old + (topl_col + 2 <= olen ? topl_col + 2 : olen), msg, scr_x);
        }
        topl_ptr = toplines[topl_cur];
        while (*topl_ptr != '\0')
            topl_ptr++;
        e = topl_ptr;
        *e++ = ' ';
        *e++ = ' ';
        strcpy(e, msg);
        topl_ptr = e;
    } else {
        topl_ptr = toplines[topl_cur];
        strcpy(topl_ptr, msg);
        if (topl_state == 0) {
            if (scr_y == 0)
                port_putch('\r');
            else
                scr_home();
            port_puts(topl_ptr);
            scr_x = (int)strlen(topl_ptr);
        } else {
            topl_overlay(toplines[other], topl_ptr, 0);
        }
    }

    *topl_end(topl_cur) = scr_x;
    topl_state = 3;
    topl_col = scr_x;
    if (scr_lasty < scr_x)
        scr_lasty = scr_x;
}

/* =====================================================================================
 * ask_key -- EXE f de64.  Read a key on the message line.  If accept is non-NULL, only keys
 * in the string (or ESC) are returned; other keys beep.
 * ===================================================================================== */
int ask_key(const char *accept)
{
    int c;

    scr_gotoxy(topl_col, 0);
    scr_clreol();
    topl_state = 2;
    c = port_getkey();
    if (accept != NULL) {
        while (c != 0x1b) {
            if (c >= 0 && strchr(accept, c) != NULL)
                return c;
            port_putch(7);
            c = port_getkey();
        }
    }
    return c;
}

/* =====================================================================================
 * getlin -- EXE f deb9.  Read a line of text into linebuf, echoing on the message line.
 * Ends on EOF, CR, ESC or LF; returns the terminating key.
 * ===================================================================================== */
int getlin(void)
{
    char *p = linebuf;           /* bp+4: input position */
    char *m;                     /* bp+6: end of text in the top-line buffer */
    int overflow = 0;            /* bp+0xa: characters typed past the right edge */
    int c;

    scr_gotoxy(topl_col, 0);
    scr_clreol();
    topl_state = 2;
    m = topl_ptr;
    while (*m)
        m++;

    for (;;) {
        c = port_getkey();
        if (c == -1 || c == '\r' || c == 0x1b || c == '\n') {
            *p = '\0';
            if (overflow == 0)
                *m = '\0';
            *topl_end(topl_cur) = topl_col;
            scr_lasty = topl_col;
            return c;
        }
        if (c == 8 || c == 0x7f) {
            if (p == linebuf) {
                port_putch(7);
            } else {
                p--;
                if (overflow != 0) {
                    port_putch((unsigned char)*p);
                    port_putch(8);
                    overflow--;
                } else {
                    port_puts("\b \b");
                    *m-- = '\0';       /* sic: EXE zeroes the old end, then steps back */
                    topl_col--;
                }
            }
            continue;
        }
        if (p >= linebuf + 118) {                  /* deviation: the EXE's 120-byte buffer had no limit */
            port_putch(7);
            continue;
        }
        *p = (char)c;
        port_putch(c);
        p++;
        if (scr_x == 0x4d) {
            overflow++;
            port_putch(8);
        } else {
            scr_x++;
            *m++ = (char)c;
            topl_col++;
        }
    }
}

/* =====================================================================================
 * swallowed_screen -- EXE f dfe1.  Clear the screen and draw the 3x3 "inside a monster" box
 * around the player (CP437 box glyphs, 0x01 = the player smiley).
 * ===================================================================================== */
void swallowed_screen(void)
{
    scr_clear();
    scr_gotoxy(u_oldx - 1, u_oldy);
    port_puts("/\xc4\\");
    scr_x += 3;
    scr_gotoxy(u_oldx - 1, u_oldy + 1);
    port_puts("\xb3\x01\xb3");
    scr_x += 3;
    scr_gotoxy(u_oldx - 1, u_oldy + 2);
    port_puts("\\\xc4/");
    scr_x += 3;
    redraw_flags = 1;
    bot();
}

/* =====================================================================================
 * prl1 -- EXE f e051.  Apply fn to the cell p and then to the cells that a step of `delta`
 * (an element of dirs[], in cell-index units) newly brings into view: the neighbours at
 * right angles to the move (orthogonal moves) or the two-cell-deep L-shaped fringe
 * (diagonal moves).
 * ===================================================================================== */
void prl1(pos_t p, int delta, int (*fn)(pos_t))
{
    fn(p);
    switch (delta) {
    case -23: case 23:           /* west / east: column neighbours above and below */
        fn(p + 1);
        fn(p - 1);
        break;
    case 24:                     /* south-east */
        fn(p - 2); fn(p - 1); fn(p - 46); fn(p - 23);
        break;
    case 22:                     /* north-east */
        fn(p - 46); fn(p - 23); fn(p + 1); fn(p + 2);
        break;
    case -22:                    /* south-west */
        fn(p - 2); fn(p - 1); fn(p + 23); fn(p + 46);
        break;
    case -24:                    /* north-west */
        fn(p + 23); fn(p + 46); fn(p + 1); fn(p + 2);
        break;
    default:                     /* north / south: row neighbours left and right */
        fn(p - 23);
        fn(p + 23);
        break;
    }
}

/* =====================================================================================
 * Cell callbacks used with for_each_cell (jump table at DS:3664 in the EXE).
 * ===================================================================================== */

/* EXE f e620 */
static void light_cell(pos_t p)
{
    levl[p].fl |= CF_LIT;
    newsym(p);
}

/* EXE f e63f: a cell is no longer lit / in sight */
static void unsee_cell(pos_t p)
{
    struct monst *m;

    levl[p].fl &= (unsigned char)~CF_CANSEE;
    m = find_mon_at(p);
    if (m != NULL && (m->mb4 & 0x40) == 0 && levl[p].scrsym == m->mdat.mlet) {
        show_background(p);
        return;
    }
    if (levl[p].scrsym == 0xb0 && (levl[p].fl & CF_LIT) == 0 && u_blind == 0) {
        if ((levl[p].fl & CF_NEW) == 0 || (levl[p].fl & CF_SEEN) != 0) {
            if (levl[p].fl & CF_SEEN)
                set_glyph(p, ' ');
        } else {
            levl[p].fl &= (unsigned char)~CF_NEW;
        }
    }
}

/* EXE f e6e3 */
static void unsee_if_visible(pos_t p)
{
    unsigned char f = levl[p].fl;
    if ((f & CF_CANSEE) && ((f & CF_LIT) == 0 || (levl[u_pos].fl & CF_LIT) == 0))
        maybe_unsee(p);
}

/* EXE f e719 */
static void see_cell_or_self(pos_t p)
{
    if (p == u_pos)
        show_you();
    else
        newsym(p);
}

/* EXE f e5c1 (callback for clear_dirty_rect): settle a dirty cell without drawing it */
static void c_fix_new(pos_t p)
{
    struct rm *c = &levl[p];

    if ((c->fl & CF_NEW) == 0)
        return;
    if (c->scrsym == ' ') {
        c->fl &= 0x97;
        c->scrsym = (unsigned char)back_to_glyph(p);
    } else {
        c->fl &= (unsigned char)~CF_NEW;
        c->fl |= CF_SEEN;
    }
}

/* =====================================================================================
 * litroom -- scroll of light / lit room.   EXE f e191
 * ===================================================================================== */
void litroom(void)
{
    if (u_room == NULL) {
        pline("The corridor glows briefly.");
        return;
    }
    pline("The room is lit.");
    if ((levl[u_pos].fl & CF_LIT) == 0)
        for_each_room_cell(u_room, light_cell);
}

/* =====================================================================================
 * vision_off -- EXE f e207.  The player leaves position p: optionally redisplay p
 * (redisplay != 0), then un-see whatever the lamp / room light was showing from there.
 * ===================================================================================== */
void vision_off(pos_t p, int redisplay)
{
    if (redisplay) {
        show_background(p);
        if (u_blind != 0) {
            levl[p].fl &= (unsigned char)~CF_CANSEE;
            return;
        }
    }
    if ((levl[p].fl & CF_LIT) == 0) {
        if (u_lamps == 0)
            levl[p].fl &= (unsigned char)~CF_CANSEE;
        else
            for_each_cell(p - 24, p + 24, unsee_cell);
    } else {
        struct room *r = roomat(p);
        if (r != NULL)
            for_each_room_cell(r, unsee_cell);
        if (u_lamps == 0)
            return;
        {
            int t = levl[u_pos].fl & CF_TYPE;
            if (t == 4 || t == 5)
                for_each_cell(p - 24, p + 24, unsee_cell);
        }
    }
}

/* EXE f e2f9: one lamp went out */
void lamp_out(void)
{
    unsigned char f;

    if (--u_lamps != 0)
        return;
    f = levl[u_pos].fl;
    if ((f & CF_LIT) == 0 || (f & CF_TYPE) == 4 || (f & CF_TYPE) == 5)
        for_each_cell(u_pos - 24, u_pos + 24, unsee_if_visible);
}

/* EXE f e353: the player has arrived at u_pos: see by room light / lamp */
void vision_on(void)
{
    pos_t p = u_pos;

    if (u_blind != 0 || (u_lamps == 0 && (levl[p].fl & CF_LIT) == 0)) {
        levl[p].fl |= CF_CANSEE;
        show_you();
        return;
    }
    if (levl[p].fl & CF_LIT) {
        if (u_room != NULL)
            for_each_room_cell(u_room, see_cell_or_self);
        {
            int t = levl[u_pos].fl & CF_TYPE;
            if (t != 4 && t != 5)
                return;
        }
        if (u_lamps == 0)
            return;
    }
    for_each_cell(p - 24, p + 24, see_cell_or_self);
}

/* =====================================================================================
 * search_cell -- EXE f e473 (0 direct callers; used as a callback by the search command).
 * One-in-seven chance to discover a secret door or an unseen trap in cell p.
 * ===================================================================================== */
void search_cell(pos_t p)
{
    struct gen *trap;

    if (rn2(7) != 0)
        return;
    if ((levl[p].fl & CF_TYPE) == 3) {                     /* secret door */
        levl[p].fl = (unsigned char)((levl[p].fl & 0xf8) | 4);
        set_glyph(p, 0xce);
        if (u_blind == 0)
            levl[p].fl |= CF_CANSEE;
        if (++u_score_lo == 0)
            u_score_hi++;
        nomul(0);
        return;
    }
    trap = find_trap_at(p);
    if (trap == NULL)
        return;
    if (gv_48b2 != 0 && (trap->gflag & GFLAG_SEEN) != 0) {
        if (rn2(8) != 0)
            return;
    }
    nomul(0);
    if (++u_score_lo == 0)
        u_score_hi++;
    pline("You find a%s", trapname[trap->gflag & 0xfeff]);
    if ((trap->gflag & GFLAG_SEEN) == 0) {
        trap->gflag |= GFLAG_SEEN;
        set_glyph(p, '^');
    }
}

/* EXE f e57d: mark a cell as lit */
void set_cell_lit(pos_t p)
{
    levl[p].fl |= CF_LIT;
}

/* EXE f e596: create a gold pile (amount gv_1748) at cell p */
void put_gold_at(pos_t p)
{
    mkobj(gv_1748);
    fobj->opos = p;
    levl[p].fl |= CF_GOLD;
}

/* =====================================================================================
 * Shop code.  shopkeeper = shopkeeper, shop_room = shop room (struct room *), gv_4772 = debt /
 * grudge counter (-1 = player robbed the shop), gv_477e = bill list, gv_477a = shopkeeper
 * name.  room.w[0] = the shop door cell, room.w[6] = "bill open" flag.
 * ===================================================================================== */

/* EXE f e73a: the player left the shop with unpaid goods.  Drop the bill (the objects that
 * were only on it are freed), forgive nothing, and make the shopkeeper angry. */
void shop_walk_out(void)
{
    struct bill *b, *next;

    for (b = bill_head(); b != NULL; b = next) {
        next = b->next;
        if ((b->obj->ofl & OFL_UNPAID) == 0)
            free(b->obj);
        else
            b->obj->ofl &= (unsigned short)~OFL_UNPAID;
        free(b);
    }
    set_bill_head(NULL);
    for (struct obj *fo = fobj; fo != NULL; fo = fo->nobj)
        fo->ofl &= (unsigned short)~OFL_UNPAID;      /* floor objects (DS:4608) lose the unpaid mark */
    if (shopkeeper != NULL)
        SHK_SET_ANGRY(shopkeeper);
}

/* EXE f ed22: list price of one stack of obj (before shopkeeper adjustments) */
int getprice(const struct obj *o)
{
    int price = 0;       /* EXE leaves this uninitialised for unknown classes; GUESS 0 */
    int t = o->otyp;

    switch (o->olet) {
    case ',':                                   /* food */
        price = (t + rnd(3)) * 200;
        break;
    case '"':                                   /* amulet */
        price = (t < 7) ? amulet_cost[t] : 0;
        break;
    case '[': {                                 /* armor */
        int idx = (t == 0) ? 2 : t;
        price = obj_spe(o) * 100 + (idx < 11 ? armor_cost[idx] : 0) * 15;
        break;
    }
    case '%':
        price = (t != 0) ? 4 : 8;
        break;
    case '?':                                   /* scroll */
        price = rnd(16) * 100;
        break;
    case '!':                                   /* potion */
        price = rnd(12) * 50;
        break;
    case ')': {                                 /* weapon */
        int mult = (t < 4) ? 2 : 20;
        price = (t < 28 ? weapon_cost[t] : 0) * mult + obj_spe(o) * 50;
        break;
    }
    case '=':                                   /* ring */
        price = t * 80 + rnd(10) * 5;
        break;
    case '*':                                   /* gem */
        price = rnd(9) * 200;
        break;
    case '/': {                                 /* wand */
        int base = obj_spe(o) * 50;
        price = base + rnd(7) * 10;
        if (price > 10000)
            price = 10000;
        if (price < 100)
            price = 100;
        break;
    }
    default:
        break;
    }
    price = (short)price;
    if (price < 2)
        price = 2;
    if (o->olet != '[')
        price = (short)(price * OBJ_LOW6(o));
    return price;
}

/* EXE f ecb3: remove obj from the bill */
void subfrombill(struct obj *o)
{
    struct bill *b, *prev = NULL;

    for (b = bill_head(); b != NULL; prev = b, b = b->next)
        if (b->obj == o)
            break;
    if (b == NULL)
        return;
    if (prev == NULL)
        set_bill_head(b->next);
    else
        prev->next = b->next;
    if (bill_head() == NULL)
        shop_room->w[6] = 0;
    if ((o->ofl & OFL_UNPAID) == 0)
        free(o);
    else
        o->ofl &= (unsigned short)~OFL_UNPAID;
    free(b);
}

/* EXE f ea61: put obj on the bill */
void addtobill(struct obj *o)
{
    struct bill *b;
    struct room *r;
    unsigned short price;

    if (o->ofl & OFL_UNPAID) {
        o->ofl &= (unsigned short)~OFL_UNPAID;
        return;
    }
    b = (struct bill *)alloc(sizeof *b);
    b->next = bill_head();
    set_bill_head(b);
    r = shop_room;
    if ((levl[r->w[0]].fl & CF_TYPE) == 4)
        r->w[6] = 1;
    b->obj = o;
    price = (unsigned short)getprice(o);
    if (shop_debt == -1)
        price = (unsigned short)(price + 10000);
    price = (unsigned short)(price + (price >> 2) + dlevel * 5 + shop_debt);
    b->price = price;
    o->ofl |= OFL_UNPAID;
}

/* EXE f eb01: the player drops/sells obj; the shopkeeper offers to buy it */
void sellobj(struct obj *o)
{
    struct monst *shk = shopkeeper;
    unsigned short offer;
    int c;

    if ((levl[u_pos].fl & CF_TYPE) != 7 || u_room != roomat(shk->mpos) || shop_debt == -1) {
        if ((o->ofl & OFL_UNPAID) == 0)
            o->ofl |= OFL_UNPAID;
        else
            subfrombill(o);
        return;
    }
    if (o->ofl & OFL_UNPAID) {
        subfrombill(o);
        return;
    }
    if (SHK_GOLD(shk) == 0) {
        pline("%s is broke!", shk_name);
        o->ofl |= OFL_UNPAID;
        return;
    }
    offer = (unsigned short)(getprice(o) - shop_debt);
    if (SHK_MOOD(shk) == 0)
        offer = (unsigned short)(offer - (short)offer / 3);
    if ((short)offer < 2)
        offer = 2;
    if ((unsigned)SHK_GOLD(shk) < offer) {
        if ((unsigned)SHK_GOLD(shk) < 3)
            SHK_GOLD(shk) = offer;
        else
            offer = (unsigned short)SHK_GOLD(shk);
    }
    pline("He'll pay %u for %s.  Do you accept?", (unsigned)offer,
          (o->olet == '[' || OBJ_LOW6(o) < 2) ? "it" : "them");
    c = ask_key(yn_keys);
    if (c == 'y' || c == 'Y') {
        if (shop_debt > 10)
            shop_debt -= 10;
        if (SHK_MOOD(shk) == 0 && rn2(3) != 0) {
            SHK_SET_CALM(shk);
            pline("%s calms down.", shk_name);
        }
        SHK_GOLD(shk) -= offer;
        u_gold += offer;
        redraw_flags |= 2;
    } else {
        o->ofl |= OFL_UNPAID;
        shop_debt += dlevel * 6;
    }
}

/* =====================================================================================
 * dopay -- the 'pay' command.   EXE f e7c2
 * ===================================================================================== */
void dopay(void)
{
    struct monst *shk = shopkeeper;
    struct bill *b, *next;

    if (in_shop == 0) {
        pline("You are not in a shop.");
        nomul(0);
        return;
    }
    if (shop_room != roomat(shk->mpos)) {
        pline("%s isn't here.", shk_name);
        nomul(0);
        return;
    }
    if (bill_head() != NULL) {
        for (b = bill_head(); b != NULL; b = next) {
            unsigned short price = b->price;
            struct obj *o = b->obj;
            unsigned short saved;

            next = b->next;                        /* b may be freed below */
            if (SHK_MOOD(shk) == 0)
                price = (unsigned short)(price + price / 3);
            if (u_gold < price) {
                strcpy(linebuf, "You can't afford ");
                saved = o->ofl;
                o->ofl &= (unsigned short)~OFL_UNPAID;
                objnam(o, linebuf + 17);
                if (saved & OFL_UNPAID)
                    o->ofl |= OFL_UNPAID;
                pline(linebuf);
                if (b->price > 10) {
                    shop_debt++;
                    b->price = (unsigned short)(b->price - 10);
                }
            } else {
                int c;

                snprintf(linebuf, sizeof linebuf, "You owe %u for ", (unsigned)price);
                saved = o->ofl;
                o->ofl &= (unsigned short)~OFL_UNPAID;
                objnam(o, linebuf + strlen(linebuf));
                if (saved & OFL_UNPAID)
                    o->ofl |= OFL_UNPAID;
                strcat(linebuf, "  Pay it?");
                pline(linebuf);
                c = ask_key(yn_keys);
                if (c == 'y' || c == 'Y') {
                    if (shop_debt > 10)
                        shop_debt -= 10;
                    subfrombill(o);
                    u_gold -= price;
                    SHK_GOLD(shk) += price;
                    redraw_flags |= 2;
                    SHK_SET_CALM(shk);
                } else {
                    shop_debt += dlevel * 6;
                    if (c == 0x1b)
                        return;
                }
            }
        }
        return;
    }

    /* nothing on the bill */
    nomul(0);
    if (SHK_MOOD(shk) != 0) {
        pline("You don't owe %s anything.", shk_name);
        return;
    }
    if (u_gold == 0) {
        pline("You have no money.");
        return;
    }
    {
        const char *what;
        if (u_gold < 1001) {
            SHK_GOLD(shk) += u_gold;
            u_gold = 0;
            what = "all your";
        } else {
            u_gold -= 1000;
            SHK_GOLD(shk) += 1000;
            what = "1000";
        }
        redraw_flags |= 2;
        pline("To calm %s down, you give him %s gp.", shk_name, what);
    }
    if (rn2(3) == 0 || shop_debt == -1) {
        pline("He is still angry.");
    } else {
        pline("%s calms down.", shk_name);
        SHK_SET_CALM(shk);
    }
}

/* =====================================================================================
 * cornline -- the "corner text list" used by inventory, discoveries, look, help ...
 * EXE f063.  cornline(fmt, ...) writes one formatted line at screen row (lines+1), column 0,
 * over the map; the width of each row's text is remembered so that cornline(NULL, wait)
 * can repaint the map cells underneath (or redraw everything).  After 22 lines it asks for
 * a key and starts over at the top.
 * ===================================================================================== */
#define CORN_MAXLINES 0x16
#define CORN_MAXWIDTH 0x4e
static int corner_ext[24];                       /* EXE DS:4f73: width of text on each row (0 = untouched) */
static const char corner_more[] = "--Type space to continue--";   /* DS:4f58 */

/* EXE f34e: wait for space, return or newline */
static void wait_for_space(void)
{
    int c;
    do {
        c = port_getkey();
    } while (c != ' ' && c != '\r' && c != '\n' && c != -1);
}

void cornline(const char *fmt, ...)
{
    if (fmt != NULL) {
        char buf[0x80];
        va_list ap;
        int len;

        if (gv_4fa3 == CORN_MAXLINES && fmt != corner_more) {   /* screen full: --More-- and wrap */
            scr_gotoxy(0, 0x17);
            port_puts(more_str);
            wait_for_space();
            port_putch('\r');
            if (gv_4f9f < 8)
                gv_4f9f = 8;
            gv_4fa3 = 0;
        }
        va_start(ap, fmt);
        vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        len = (int)strlen(buf);
        if (len > CORN_MAXWIDTH) {
            buf[CORN_MAXWIDTH] = '\0';
            len = CORN_MAXWIDTH;
        }
        scr_gotoxy(0, gv_4fa3 + 1);
        port_puts(buf);
        scr_x += len;
        if (opt_clear == 0) {
            if (corner_ext[gv_4fa3] < len) {
                corner_ext[gv_4fa3] = len;
            } else {
                /* previous text on this row was wider: repaint the leftover map cells */
                int x;
                for (x = len; x <= corner_ext[gv_4fa3]; x++) {
                    struct rm *r = &levl[XY2POS(x, gv_4fa3)];
                    if ((r->fl & CF_SEEN) == 0)
                        port_putch(' ');
                    else
                        port_putch(r->scrsym);
                    scr_x++;
                }
                corner_ext[gv_4fa3] = len;
            }
        } else {
            scr_clreol();
            corner_ext[gv_4fa3] = 0x50;
        }
        gv_4fa3++;
        return;
    } else {
        int wait, row;
        va_list ap;

        va_start(ap, fmt);
        wait = va_arg(ap, int);
        va_end(ap);
        if (wait != 0) {
            cornline(corner_more);
            wait_for_space();
        }
        gv_4fa3 = 0;
        if (gv_489c != 0 || (gv_4f99 != 0 && opt_clear != 0)) {
            for (row = 0; row < 0x18; row++)
                corner_ext[row] = 0;
            doredraw();
            return;
        }
        for (row = 0; row < ROWNO; row++) {
            int ext = corner_ext[row], x0, x1, x, blanks;
            if (ext == 0)
                continue;
            corner_ext[row] = 0;
            if (opt_clear == 0) {
                x0 = 0;
                x1 = ext;
                scr_gotoxy(0, row + 1);
            } else {
                scr_gotoxy(0, row + 1);
                scr_clreol();
                x0 = 0;
                x1 = 0x50;
            }
            blanks = 0;
            for (x = x0; x < x1; x++) {
                struct rm *r = &levl[XY2POS(x, row)];
                if ((r->fl & CF_SEEN) == 0) {
                    blanks++;
                } else {
                    if (blanks != 0 && opt_clear == 0) {
                        while (blanks != 0) {
                            blanks--;
                            port_putch(' ');
                            scr_x++;
                        }
                    }
                    put_map_char(x, row, r->scrsym);
                }
            }
            if (blanks != 0) {
                if (opt_clear == 0 && blanks + scr_x != 0x50) {
                    while (blanks-- != 0) {
                        port_putch(' ');
                        scr_x++;
                    }
                } else {
                    scr_clreol();
                }
            }
        }
    }
}
