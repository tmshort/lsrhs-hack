/* hack.misc.c -- module m3 of the HACK.EXE reconstruction (EXE 0x41da..0x5f55).
 *
 * Level-file I/O, done()/score list, quit, alloc, names, poison, HACK= option parsing, timers,
 * lamp burn, hunger, regeneration, player stat set-up, rust, level loss, teleport, object stack
 * merging and the start-of-game purchase menu.
 *
 * Portability notes
 *  - Level files use a portable, field-by-field format (little-endian 16-bit words, see wr16/rd16)
 *    that keeps the section order and counts of the EXE format (levl, moves, nroom, rooms, trailer,
 *    stairs, monsters, "obj" list, "trap" list, gold list, timers).
 *  - hack.lst records keep the EXE layout (10 x 66 bytes, little endian).
 *  - Output goes through port_puts(); lib_printf (EXE f0127) is the static con_printf() below and
 *    lib_puts (f6d3) is dputs() (string + CRLF).
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "hack.h"
#include "port.h"

/* ------------------------------------------------------------------------------------------
 * Readable aliases for globals that hack.h only knows by DS offset.
 * (names.tsv evidence is in analysis/NOTES_m3.md)
 * ---------------------------------------------------------------------------------------- */
#define opt_passgo_flag   opt_passgo    /* DS:4854: option "passgo" */
#define opt_clear_flag    opt_clear     /* DS:4856: option "clear"  */
#define opt_take_flag     opt_take      /* DS:4858: option "take"   */
#define opt_takeask_flag  opt_takeask   /* DS:485a: option "takeask"                           */
#define opt_list_flag     opt_list      /* DS:485c: option "list"                              */
#define Blind             gv_48a4       /* DS:48a4 blindness flag/timer slot                   */
#define Confusion         gv_48a0       /* DS:48a0 confusion timer slot                        */
#define Poison_res        gv_48ba       /* DS:48ba poison resistance                           */
#define hunger_state      gv_4896       /* DS:4896 0 not hungry .. 3 fainting                  */
#define u_str             gv_488a       /* DS:488a strength                                    */
#define u_strmax          gv_488c       /* DS:488c maximum strength                            */
#define u_dmgbonus        gv_488e       /* DS:488e damage bonus (strength table + ring)        */
#define u_hitbonus        gv_4890       /* DS:4890 to-hit bonus (level-1 + strength table)     */
#define u_nextexp         gv_487e       /* DS:487e experience threshold for next level         */
#define nolamp_count      gv_4884       /* DS:4884 number of burning lamps/lit things          */
#define no_teleport       gv_4892       /* DS:4892 level forbids teleporting                   */
#define u_swallowed       gv_489c       /* DS:489c                                              */
#define u_trapped         gv_4898       /* DS:4898                                              */
#define run_flag          gv_4850       /* DS:4850 running/"moving" state                      */
#define run_redisplay     gv_4852       /* DS:4852                                              */
#define hunger_ring       gv_48b0       /* DS:48b0                                              */
#define hunger_quick      gv_48aa       /* DS:48aa fast-hunger timer slot (poisoned() case 8 arms it) */
#define slow_poison_slot  gv_48aa
#define TIMER_HUNGER      (timers[0])   /* DS:4780 */
#define TIMER_REGEN       (timers[1])   /* DS:478a */

/* cell flag bits (CELL_FL_20 = remembered/displayed) come from hack.h */

/* otyp-indexed "discovered/seen" byte table, DS:4de8 (18 entries).
 * NEEDS-GLOBAL: unsigned char objdisc[18] DS:4de8   (declared in proto_m3.h) */

/* ------------------------------------------------------------------------------------------
 * Small output helpers standing in for the Lattice runtime (EXE f0127 printf, f6d3 puts)
 * ---------------------------------------------------------------------------------------- */
static void con_printf(const char *fmt, ...)       /* EXE f0127 lib_printf */
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    port_puts(buf);
}

static void dputs(const char *s)                /* EXE f6d3 lib_puts: string then CRLF */
{
    port_puts(s);
    port_puts("\r\n");
}

/* ------------------------------------------------------------------------------------------
 * Level file primitives: 16-bit little endian words
 * ---------------------------------------------------------------------------------------- */
static void wr8(int fd, int v)
{
    unsigned char b = (unsigned char)v;
    port_write(fd, &b, 1);
}

static void wr16(int fd, int v)
{
    unsigned char b[2];
    b[0] = (unsigned char)(v & 0xff);
    b[1] = (unsigned char)((v >> 8) & 0xff);
    port_write(fd, b, 2);
}

static int rd8(int fd)
{
    unsigned char b = 0;
    port_read(fd, &b, 1);
    return b;
}

static int rd16(int fd)                         /* sign-extended 16-bit word */
{
    unsigned char b[2] = {0, 0};
    port_read(fd, b, 2);
    return (short)(b[0] | (b[1] << 8));
}

static unsigned urd16(int fd) { return (unsigned)rd16(fd) & 0xffff; }

static void wrstr(int fd, const char *s)        /* length byte + chars; length 0 = NULL/empty */
{
    int n = s ? (int)strlen(s) : 0;
    if (n > 255) n = 255;
    wr8(fd, n);
    if (n) port_write(fd, s, (unsigned)n);
}

static const char *rdstr(int fd)
{
    int n = rd8(fd);
    char *p;
    if (n == 0) return NULL;
    p = alloc((unsigned)n + 1);
    port_read(fd, p, (unsigned)n);
    p[n] = 0;
    return p;
}

/* Is this a room-bound timer?  The EXE tested whether the timer argument was an address inside
 * the room table (DS:460a..4771); here the argument is a room index, so test the callback. */
static int timer_is_room_bound(const struct timer *t)
{
    return t->when != 0 && t->fn != NULL
        && (t->fn == TIMER_FN(room_explode) || t->fn == TIMER_FN(room_boulder)
            || t->fn == TIMER_FN(room_summon) || t->fn == TIMER_FN(room_slide_walls));
}

/* ------------------------------------------------------------------------------------------
 * Level file names
 * ---------------------------------------------------------------------------------------- */

/* EXE f41da: build "level.N" in levelname[] (the text after the '.' is replaced by N). */
void set_levelname(int n)
{
    char *p = levelname;
    while (*p != '.') p++;
    snprintf(p + 1, sizeof levelname - (size_t)(p + 1 - levelname), "%d", n);
}

/* EXE f481f: delete level.1, level.2, ... until a delete fails. */
void delete_levelfiles(void)
{
    int n = 1;
    for (;;) {
        set_levelname(n);
        if (port_unlink(levelname) != 0) break;
        n++;
    }
}

/* ------------------------------------------------------------------------------------------
 * Saving a level
 * ---------------------------------------------------------------------------------------- */
static void unlink_mon(struct monst *m)         /* EXE f560 lib_unlink_node(m, &fmon) */
{
    struct monst **pp = &fmon;
    while (*pp && *pp != m) pp = &(*pp)->nmon;
    if (*pp) *pp = m->nmon;
}

/* map a template pointer to a stable index: 1+(0..55) mon[][], 57.. mon_extra[]; 0 = none */
static int template_index(const struct permonst *p)
{
    const struct permonst *base = &mon[0][0];
    if (p >= base && p < base + 56) return 1 + (int)(p - base);
    if (p >= mon_extra && p < mon_extra + 3) return 57 + (int)(p - mon_extra);
    return 0;
}

static const struct permonst *template_from_index(int i)
{
    if (i >= 1 && i <= 56) return &mon[0][0] + (i - 1);
    if (i >= 57 && i <= 59) return &mon_extra[i - 57];
    return NULL;
}

static struct obj *get_minvent(const struct monst *m) { return m->minvent; }
static void set_minvent(struct monst *m, struct obj *p) { m->minvent = p; }

/* write one inventory item of a monster (6 bytes in this format); olet==0 is the terminator */
static void write_item(int fd, const struct obj *o)
{
    wr16(fd, o->opos);
    wr8(fd, o->olet);
    wr8(fd, o->otyp);
    wr16(fd, o->ofl);
}

/* EXE f4447: write one monster (and its inventory) to the level file and free it. */
void savemon(int fd, struct monst *m)
{
    struct obj *o, *next;

    wr16(fd, template_index(m->data));           /* 0 would read back as the end marker */
    wr16(fd, m->mpos);
    wr8(fd, m->mb4);
    wr8(fd, m->mb5);
    wr8(fd, m->mdat.mlet);
    wr16(fd, m->mdat.mhd);
    wr8(fd, m->mdat.m5);
    wr8(fd, m->mdat.m6);
    wr8(fd, m->mdat.m7);
    wr8(fd, m->mdat.m8);
    wr8(fd, m->mdat.m9);
    wr16(fd, m->mdat.attk);
    wr16(fd, m->mdat.mflags);
    wr16(fd, m->mdat.m14);
    wr16(fd, m->mhp);
    wr16(fd, m->orig_hp);
    wr16(fd, m->mw1c);
    wr16(fd, get_minvent(m) != NULL);            /* inventory follows? */
    if (get_minvent(m) != NULL) {
        for (o = get_minvent(m); o; o = next) {
            next = o->nobj;
            write_item(fd, o);
            free(o);
        }
        wr16(fd, 0); wr8(fd, 0); wr8(fd, 0); wr16(fd, 0);   /* terminating item */
    }
    free(m);
}

static void write_monster_end(int fd)           /* EXE: 0x20 zero bytes (data == NULL) */
{
    wr16(fd, 0);
}

/* EXE f4209: write level.N, freeing every list. */
void savelev(void)
{
    int fd, i;
    struct monst *m, *nm;
    struct obj *o, *no;
    struct gen *g, *ng;
    struct timer *t;
    int roomidx;

    set_levelname(dlevel);
    fd = port_open(levelname, 'w');
    port_write(fd, levl, sizeof levl);           /* 0xe60 bytes, 2 per cell */
    wr16(fd, (int)(moves & 0xffff));
    wr16(fd, nroom);
    for (i = 0; i < MAXROOM; i++) {              /* 0x168 bytes in the EXE */
        const struct room *r = &rooms[i];
        int k;
        wr16(fd, r->lx); wr16(fd, r->hx); wr16(fd, r->ly); wr16(fd, r->hy);
        for (k = 0; k < 7; k++) wr16(fd, r->w[k]);
        wr16(fd, r->fl);
    }
    /* trailer (EXE: 0xc bytes at DS:4772) -- pointers are stored symbolically */
    roomidx = 0;
    if (shop_room >= rooms && shop_room < rooms + MAXROOM)
        roomidx = 1 + (int)(shop_room - rooms);
    wr16(fd, gv_4772);
    wr16(fd, roomidx);                           /* DS:4774: shop room */
    wr16(fd, shopkeeper != NULL);                   /* DS:4776: shopkeeper (saved first below) */
    wr16(fd, shk_pos);               /* DS:4778: shop door position */
    wrstr(fd, shk_name);                         /* DS:477a */
    wrstr(fd, shk_type);                         /* DS:477c */
    wr16(fd, xupstair);
    wr16(fd, xdnstair);

    if (shopkeeper != NULL) {                       /* shopkeeper goes first */
        unlink_mon(shopkeeper);
        savemon(fd, shopkeeper);
    }
    for (m = fmon; m; m = nm) {
        nm = m->nmon;
        savemon(fd, m);
    }
    write_monster_end(fd);

    for (g = fgold; g; g = ng) {                 /* gold: pos, amount */
        ng = g->ngen;
        wr16(fd, g->gpos);
        wr16(fd, (int)g->gflag);
        free(g);
    }
    wr16(fd, 0); wr16(fd, 0);
    for (g = ftrap; g; g = ng) {                 /* pos, flag word */
        ng = g->ngen;
        wr16(fd, g->gpos);
        wr16(fd, (int)g->gflag);
        free(g);
    }
    wr16(fd, 0); wr16(fd, 0);
    for (o = fobj; o; o = no) {                  /* floor objects: pos, olet, otyp, ofl */
        no = o->nobj;
        wr16(fd, o->opos);
        wr8(fd, o->olet);
        wr8(fd, o->otyp);
        wr16(fd, o->ofl);
        free(o);
    }
    wr16(fd, 0); wr8(fd, 0); wr8(fd, 0); wr16(fd, 0);

    for (t = timers; t < timers + NTIMER; t++) { /* only room-bound timers are kept */
        if (timer_is_room_bound(t)) {
            wr16(fd, (int)t->when);
            wr16(fd, 0); wr16(fd, t->arg); wr16(fd, 0); wr16(fd, 0);
            t->when = 0;
        }
    }
    wr16(fd, 0); wr16(fd, 0); wr16(fd, 0); wr16(fd, 0); wr16(fd, 0);
    fobj = NULL;
    fmon = NULL;
    ftrap = NULL;
    fgold = NULL;
    port_close(fd);
}

/* ------------------------------------------------------------------------------------------
 * Loading a level
 * ---------------------------------------------------------------------------------------- */

/* EXE f46cc: read one monster record.  Returns the new monster (already linked at the head
 * of fmon), or NULL at the end marker.  Genocided monsters (template letter 0) are skipped. */
struct monst *restmon(int fd, unsigned elapsed)
{
    struct monst rec;
    int idx, hasinv;
    struct monst *m;
    struct obj *inv;
    unsigned missing;

    for (;;) {
        idx = rd16(fd);
        if (idx == 0) return NULL;               /* data == NULL: end marker */
        memset(&rec, 0, sizeof rec);
        rec.data = template_from_index(idx);
        rec.mpos = rd16(fd);
        rec.mb4 = (unsigned char)rd8(fd);
        rec.mb5 = (unsigned char)rd8(fd);
        rec.mdat.mlet = (unsigned char)rd8(fd);
        rec.mdat.mhd = (short)rd16(fd);
        rec.mdat.m5 = (unsigned char)rd8(fd);
        rec.mdat.m6 = (unsigned char)rd8(fd);
        rec.mdat.m7 = (unsigned char)rd8(fd);
        rec.mdat.m8 = (unsigned char)rd8(fd);
        rec.mdat.m9 = (unsigned char)rd8(fd);
        rec.mdat.attk = (unsigned short)rd16(fd);
        rec.mdat.mflags = (unsigned short)rd16(fd);
        rec.mdat.m14 = (short)rd16(fd);
        rec.mhp = rd16(fd);
        rec.orig_hp = rd16(fd);
        rec.mw1c = rd16(fd);
        hasinv = rd16(fd);
        rec.mdat.mname = rec.data ? rec.data->mname : NULL;

        if (rec.data == NULL || rec.data->mlet == 0) {   /* genocided while away */
            if (levl[rec.mpos].scrsym == rec.mdat.mlet)
                show_background(rec.mpos);               /* wipe its glyph from the display */
            if (hasinv) {                        /* skip the inventory records */
                int olet;
                do {
                    rd16(fd);
                    olet = rd8(fd);
                    rd8(fd);
                    rd16(fd);
                } while (olet != 0);
            }
            continue;                            /* EXE: tail call on the next record */
        }

        if (hasinv) {                            /* rebuild inventory (order reverses) */
            inv = NULL;
            for (;;) {
                struct obj it, *n;
                memset(&it, 0, sizeof it);
                it.opos = rd16(fd);
                it.olet = (char)rd8(fd);
                it.otyp = (unsigned char)rd8(fd);
                it.ofl = (unsigned short)rd16(fd);
                if (it.olet == 0) break;
                it.nobj = inv;
                n = alloc(sizeof *n);
                *n = it;
                inv = n;
            }
            set_minvent(&rec, inv);
        }

        missing = (unsigned short)(rec.orig_hp - rec.mhp);
        if (missing != 0 && elapsed != 0) {
            unsigned n = elapsed;
            if ((rec.mdat.mflags & 0x100) == 0) {
                unsigned div = (unsigned short)(0x12 - rec.mdat.mhd);
                if (div != 0) n = n % div;       /* GUESS: EXE would trap on a zero divisor */
            } else if (rec.mdat.mflags & 0x200) {
                n = n * 3;
            }
            if (missing < n) n = missing;
            rec.mhp += (int)n;
        }
        rec.nmon = fmon;
        m = alloc(sizeof *m);
        *m = rec;
        fmon = m;
        return m;
    }
}

/* EXE f44bb: read level.N, or make a new level if there is no file. */
void getlev(void)
{
    int fd, i, k, saved_moves, roomidx, have_shk;
    unsigned elapsed, v;
    struct obj *o;
    struct gen *g;

    set_levelname(dlevel);
    fd = port_open(levelname, 'r');
    if (fd < 0) {
        mklev();
        return;
    }
    port_read(fd, levl, sizeof levl);
    saved_moves = rd16(fd);
    elapsed = (unsigned short)(moves - (unsigned)(saved_moves & 0xffff));
    nroom = rd16(fd);
    for (i = 0; i < MAXROOM; i++) {
        struct room *r = &rooms[i];
        r->lx = rd16(fd); r->hx = rd16(fd); r->ly = rd16(fd); r->hy = rd16(fd);
        for (k = 0; k < 7; k++) r->w[k] = rd16(fd);
        r->fl = rd16(fd);
    }
    gv_4772 = rd16(fd);
    roomidx = rd16(fd);
    shop_room = roomidx > 0 ? &rooms[roomidx - 1] : NULL;
    have_shk = rd16(fd);
    shk_pos = rd16(fd);
    shk_name = rdstr(fd);
    shk_type = rdstr(fd);
    xupstair = rd16(fd);
    xdnstair = rd16(fd);

    shopkeeper = NULL;
    if (have_shk)
        shopkeeper = restmon(fd, elapsed);
    while (restmon(fd, elapsed) != NULL)
        ;

    for (;;) {                                   /* gold: pos, amount */
        int pos = rd16(fd);
        v = urd16(fd);
        if (v == 0) break;
        g = alloc(sizeof *g);
        g->ngen = fgold;
        g->gpos = pos;
        g->gflag = v;
        g->gamt = 0;
        fgold = g;
    }
    for (;;) {                                   /* "ftrap" list: pos, flag word */
        int pos = rd16(fd);
        v = urd16(fd);
        if (v == 0) break;
        g = alloc(sizeof *g);
        g->ngen = ftrap;
        g->gpos = pos;
        g->gflag = v;
        g->gamt = 0;
        ftrap = g;
    }
    for (;;) {                                   /* floor objects: pos, olet, otyp, ofl */
        int pos = rd16(fd);
        int olet = rd8(fd);
        int otyp = rd8(fd);
        unsigned ofl = urd16(fd);
        if (olet == 0) break;
        o = alloc(sizeof *o);
        o->nobj = fobj;
        o->opos = pos;
        o->olet = (char)olet;
        o->otyp = (unsigned char)otyp;
        o->ofl = (unsigned short)ofl;
        fobj = o;
    }
    do {                                         /* saved room timers are read and dropped */
        v = urd16(fd);
        for (k = 0; k < 4; k++) rd16(fd);
    } while (v != 0);
    port_close(fd);
}

/* ------------------------------------------------------------------------------------------
 * Object helpers
 * ---------------------------------------------------------------------------------------- */

/* EXE f4849: add n to the stack count (low 6 bits of ofl); 16-bit arithmetic as in the EXE. */
void obj_add_count(struct obj *o, int n)
{
    unsigned short old = o->ofl;
    o->ofl = (unsigned short)(old & 0xffc0u);
    o->ofl |= (unsigned short)(n + (old & 0x3f));
}

/* EXE f5222 (was splitobj): split one item off a stack; returns the new single object,
 * which is linked right after the original. */
struct obj *splitobj(struct obj *o)
{
    struct obj *n = alloc(sizeof *n);
    *n = *o;                                      /* EXE: memcpy of the 8-byte node */
    n->ofl = (unsigned short)((n->ofl & 0xffc0u) | 1);
    obj_add_count(o, -1);
    n->nobj = o->nobj;
    o->nobj = n;
    return n;
}

/* EXE f5766: can two objects be merged into one stack? */
int merged(const struct obj *a, const struct obj *b)
{
    char olet = a->olet;
    unsigned char otyp = a->otyp;

    if ((a->ofl & 0x80) != 0 || (b->ofl & 0x80) != 0)
        return 0;
    if (olet == b->olet && otyp == b->otyp
        && (unsigned)(a->ofl | 0x3f) == (unsigned)(b->ofl | 0x3f)
        && (a->ofl & 0x3f) + (b->ofl & 0x3f) < 0x40
        && (strchr("%?!*", olet) != NULL
            || (olet == ')' && otyp < 4)
            || (olet == '"' && (a->ofl & 0x40) == 0 && otyp > 4 && otyp < 7)))
        return 1;
    return 0;
}

/* ------------------------------------------------------------------------------------------
 * Score / death
 * ---------------------------------------------------------------------------------------- */

/* the score is a 32-bit value kept as two 16-bit words at DS:4886/4888 */
static long score_get(void)
{
    return (long)(((unsigned long)(unsigned)u_score_hi << 16) | (u_score_lo & 0xffffu));
}

static void score_add(long n)
{
    unsigned long v = (unsigned long)score_get() + (unsigned long)n;
    u_score_lo = (unsigned)(v & 0xffff);
    u_score_hi = (int)(short)((v >> 16) & 0xffff);
}

#define REC_SIZE   66                            /* 0x42 */
#define REC_COUNT  10                            /* 0x294 bytes in hack.lst */
#define REC_LEVEL  0                             /* word */
#define REC_POINTS 2                             /* long (low word, high word) */
#define REC_NAME   6                             /* char[40] */
#define REC_KILLER 0x2e                          /* char[20] */

static long rec_points(const unsigned char *r)
{
    unsigned long v = (unsigned long)r[REC_POINTS] | ((unsigned long)r[REC_POINTS + 1] << 8)
                    | ((unsigned long)r[REC_POINTS + 2] << 16) | ((unsigned long)r[REC_POINTS + 3] << 24);
    return (long)(int32_t)(uint32_t)v;
}

static void rec_set_points(unsigned char *r, long p)
{
    uint32_t v = (uint32_t)p;
    r[REC_POINTS] = (unsigned char)v;
    r[REC_POINTS + 1] = (unsigned char)(v >> 8);
    r[REC_POINTS + 2] = (unsigned char)(v >> 16);
    r[REC_POINTS + 3] = (unsigned char)(v >> 24);
}

static int rec_level(const unsigned char *r) { return (short)(r[0] | (r[1] << 8)); }
static void rec_set_level(unsigned char *r, int v) { r[0] = (unsigned char)v; r[1] = (unsigned char)(v >> 8); }

static void rec_copy_str(unsigned char *dst, const char *s, size_t cap)
{
    size_t n = strlen(s);
    if (n > cap - 1) n = cap - 1;               /* GUESS: EXE strcpy could overrun into the next record */
    memcpy(dst, s, n);
    dst[n] = 0;
}

/* EXE f4871: game over.  how is "died", "quit" or anything else ("escaped"). */
void done(const char *how)
{
    unsigned char rec[REC_COUNT][REC_SIZE];
    int fd, i, made_list;
    struct obj *o;

    port_cls();                                  /* EXE f4ef39: video re-init (clears screen) */
    if (plname == NULL)
        plname = "J. Random Hacker";
    con_printf("Goodbye %s...\r\n\n", plname);

    if (strcmp(how, "quit") == 0) {
        killer = "quit";
        con_printf("You quit on level %d", dlevel);
    } else if (strcmp(how, "died") == 0) {
        con_printf("You were killed by %s %s on level %d", an(killer), killer, dlevel);
    } else {
        score_add(150);
        killer = how;
        for (o = invent; o; o = o->nobj) {
            if (o->olet == '*') {
                unsigned v = (unsigned)((o->ofl & 0x3f) * 20u * o->otyp) & 0xffffu;
                score_add((long)(short)v);       /* 16-bit product sign-extended, as in the EXE */
            } else if (o->olet == '"' && o->otyp == 0) {
                score_add(5000);
            }
        }
        port_puts("You escaped");
    }
    con_printf(" with %ld points.\r\n", score_get());
    con_printf("and %u pieces of gold, after %u moves.\r\n", u_gold, moves);
    con_printf("You were level %d with a maximum of %d hit points when you %s.\r\n\n",
            u_lev, u_hpmax, how);

    delete_levelfiles();

    fd = port_open(HACK_SCOREFILE, 'r');
    if (fd >= 0) {
        memset(rec, 0, sizeof rec);
        port_read(fd, rec, REC_SIZE * REC_COUNT);
        port_close(fd);
    } else {
        for (i = 0; i < REC_COUNT; i++) {
            memset(rec[i], 0, REC_SIZE);
            rec_set_points(rec[i], -1L);         /* empty slot: points = -1 */
        }
    }

    made_list = 0;
    if (score_get() > rec_points(rec[REC_COUNT - 1])) {
        unsigned char *e;
        int k;
        dputs("You made the top ten list!\r\n");
        made_list = 1;
        k = REC_COUNT - 2;
        while (k >= 0 && rec_points(rec[k]) < score_get()) {
            memcpy(rec[k + 1], rec[k], REC_SIZE);    /* shift the entry down one place */
            k--;
        }
        e = rec[k + 1];
        rec_set_points(e, score_get());
        rec_set_level(e, dlevel);
        rec_copy_str(e + REC_KILLER, killer, 20);
        rec_copy_str(e + REC_NAME, plname, 40);
        fd = port_open(HACK_SCOREFILE, 'w');
        if (fd < 0) {
            dputs("Cannot write record file!\r\n");
        } else {
            port_write(fd, rec, REC_SIZE * REC_COUNT);
            port_close(fd);
        }
    } else if (opt_list_flag == 0) {
        port_exit(0);
    }
    (void)made_list;

    dputs("Number   Points     Name\r");
    for (i = 0; i < REC_COUNT; i++) {
        const unsigned char *e = rec[i];
        const char *k = (const char *)e + REC_KILLER;
        if (rec_points(e) < 0) continue;         /* high word negative = empty slot */
        con_printf("%2u      ", (unsigned)(i + 1));
        con_printf("%7ld    ", rec_points(e));
        con_printf("%s ", (const char *)e + REC_NAME);
        if (strcmp("escaped", k) == 0)
            dputs("escaped the dungeon.\r");
        else if (strcmp("quit", k) == 0)
            con_printf("quit on level %d.\r\n", rec_level(e));
        else
            con_printf("was killed on level %d by %s %s.\r\n", rec_level(e), an(k), k);
    }
    port_exit(0);
}

/* EXE f4bc0: the 'quit' command. */
void doquit(void)
{
    int c;
    pline("Really quit?");
    c = ask_key("NnYy");
    if (c == -1 || c == 'y' || c == 'Y')
        done("quit");
}

/* ------------------------------------------------------------------------------------------
 * Misc utilities
 * ---------------------------------------------------------------------------------------- */

/* EXE f4bf9 (was nomul): set the repeat/helpless counter; stops running first. */
void nomul(int nval)
{
    if (multi < 0)
        return;
    if (run_flag != 0) {
        if (nval == 0 && multi > 0x50) {
            multi--;
            return;
        }
        if (run_redisplay != 0)
            show_you();
    }
    run_flag = 0;
    multi = nval;
}

/* EXE f4c43: "an" before a vowel, else "a". */
const char *an(const char *s)
{
    return (*s != 0 && strchr("aeiou", *s) != NULL) ? "an" : "a";
}

/* EXE f4c6b: shuffle the first n entries of a pointer table (appearance randomisation). */
void shuffle(const char **tab, int n)
{
    int i, j;
    const char *tmp;
    while ((i = n - 1) > 0) {
        j = rn2(i);
        tmp = tab[j];
        tab[j] = tab[i];
        tab[i] = tmp;
        n = i;
    }
}

/* EXE f4cd7: print a monster message.  fmt starts with '%' (capital "The"/"It") or not.
 * Unseen monsters print as "it". */
void monnam(const char *fmt, const struct monst *m)
{
    if ((levl[m->mpos].fl & CELL_FL_20) == 0) {
        pline(fmt, "", (*fmt == '%') ? "It" : "it");
    } else {
        pline(fmt, (*fmt == '%') ? "The " : "the ", m->mdat.mname);
    }
}

/* EXE f4d38: fatal error. */
void panic(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    port_cls();                                  /* EXE f4ef39 */
    port_puts("Panic:   ");
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    port_puts(buf);
    dputs("\r\n");
    port_exit(100);
}

/* EXE f4d75 (was mon_line_to_you): if you are within n steps of the current monster (mtmp) along one
 * of the 8 directions, return that direction's index delta, else 0. */
int mon_line_to_you(int n)
{
    const int *dp;
    int k;
    for (k = n; k > 0; k--) {
        for (dp = dirs; *dp != 0; dp++) {
            if (u_pos == mtmp->mpos + k * *dp)
                return *dp;
        }
    }
    return 0;
}

/* EXE f546: first node of the list whose position equals p (nodes start {next, pos}) */
void *find_by_pos(pos_t p, void *list)
{
    struct link *l = list;
    while (l != NULL && l->pos != p)
        l = l->next;
    return l;
}

/* EXE f560: remove `node` from the singly linked list whose head pointer is *headp; 0 if it was found */
int unlink_node(void *node, void *headp)
{
    struct link **head = headp, *l;
    if (*head == node) {
        *head = ((struct link *)node)->next;
        return 0;
    }
    for (l = *head; l != NULL; l = l->next)
        if (l->next == node) {
            l->next = ((struct link *)node)->next;
            return 0;
        }
    return 1;
}

/* EXE f4ff7 (was eos): pointer to the terminating NUL of s. */
char *eos(char *s)
{
    while (*s != '\0') s++;
    return s;
}

/* ------------------------------------------------------------------------------------------
 * Timers
 * ---------------------------------------------------------------------------------------- */

/* EXE f5273: arm a timer.  When *flagp is already set the existing timer is extended by dur
 * (unless it is -1).  Otherwise a free slot gets {moves+dur, fn, arg, msg, flagp} and *flagp
 * is set to the slot number. */
int start_timer(int dur, timer_fn_t fn, intptr_t arg, const char *msg, int *flagp)
{
    struct timer *t;

    if (flagp != NULL && *flagp != 0) {
        if (*flagp != -1)
            timers[*flagp].when += (unsigned)dur;
        return 0;
    }
    for (t = timers; t->when != 0 && t < timers + NTIMER; t++)
        ;
    if (t >= timers + NTIMER)
        return 0;                                /* GUESS: the EXE ran off the table here */
    t->when = moves + (unsigned)dur;
    t->fn = fn;
    t->arg = (int)arg;
    t->msg = msg;
    t->flagp = flagp;
    if (flagp != NULL)
        *flagp = (int)(t - timers);
    return 0;
}

/* EXE f4fcf (was make_blind): start blindness lasting n turns; vision_on ends it. */
void make_blind(int n)
{
    vision_off(u_pos, 0);
    start_timer(n, TIMER_FN(vision_on), 0, "You can see again.", &Blind);
}

/* EXE f5304: timer callback for a burning lantern/torch/flask of oil. */
void lamp_tick(struct obj *obj)
{
    const char *what;
    int age;

    if (obj->otyp == 6) {                        /* flask of oil explodes */
        int dmg = d(2, 8);
        int hp = u_hp;
        redraw_flags |= 4;
        u_hp = hp - dmg;
        if (hp - dmg < 1)
            killer = "exploding flask";
        useup(obj);
        lamp_out();
        pline("Your burning flask explodes!");
        return;
    }
    what = (obj->otyp == 4) ? "lantern" : "torch";
    age = ((short)obj->ofl >> 8 & 0xff) - 1;
    if (age == 0) {
        if (obj->otyp == 5) {
            useup(obj);
        } else {
            obj->ofl = (unsigned short)(obj->ofl & 0xffbf);
            obj->ofl = (unsigned short)((obj->ofl & 0xff) | (age << 8));
        }
        lamp_out();
        pline("Your %s goes out.", what);
        return;
    }
    if (age < 4 && Blind == 0)
        pline("Your %s flickers.", what);
    obj->ofl = (unsigned short)((obj->ofl & 0xff) | (age << 8));
    start_timer(35, TIMER_FN(lamp_tick), (intptr_t)obj, NULL, NULL);
}

/* ------------------------------------------------------------------------------------------
 * Poison
 * ---------------------------------------------------------------------------------------- */

/* chance table at DS:1007 used by poisoned(): outcome weights summing to 100 */
static const unsigned char poison_chance[10] = { 1, 20, 10, 10, 10, 10, 10, 10, 10, 9 };

static int pick_chance(const unsigned char *tab)    /* EXE fd163 */
{
    int x = rn2(100) - tab[0];
    const unsigned char *p = tab;
    while (x >= 0) {
        p++;
        x -= *p;
    }
    return (int)(p - tab);
}

/* EXE f4dc6: something poisoned you.  what names the source ("dart" etc.). */
void poisoned(const char *what)
{
    if (Blind == 0)
        pline("The %s was poisoned!", what);
    else
        pline("You've been poisoned!");
    if (Poison_res != 0 && rn2(3) != 0) {
        pline("The poison has no effect.");
        return;
    }
    switch (pick_chance(poison_chance)) {
    case 0:                                      /* instadeath, half the time */
        if (rn2(2) != 0)
            u_hp = -1;
        break;
    case 1: {                                    /* lose strength, regain it later */
        int n = rn1(3, 2);
        losestr(n);
        start_timer(0x4b0, TIMER_FN(losestr), -1, NULL, NULL);
        start_timer(0x960, TIMER_FN(losestr), -1, NULL, NULL);
        break;
    }
    case 2: {
        int n = rn1(15, 6);
        u_hp -= n;
        redraw_flags |= 4;
        break;
    }
    case 3:
        start_timer(300, TIMER_FN(losestr), 1, "You feel weaker.", NULL);
        start_timer(200, TIMER_FN(losestr), 1, "You feel weaker.", NULL);
        start_timer(100, TIMER_FN(losestr), 1, "You feel weaker.", NULL);
        losestr(1);
        break;
    case 4:                                      /* slow poison */
        start_timer(0x4b0, TIMER_FN(losestr), 0, NULL, NULL);
        start_timer(0x49c, TIMER_FN(losestr), 1, "You are dying from slow poison.", NULL);
        start_timer(600, TIMER_FN(losestr), 1, "You are dying from slow poison.", NULL);
        start_timer(300, TIMER_FN(losestr), 1, "You feel weaker.", NULL);
        losestr(1);
        break;
    case 5:
        make_blind(25);
        break;
    case 6: {
        int n = d(4, 8);
        start_timer(n, NULL, 0, "You feel less confused now.", &Confusion);
        break;
    }
    case 7:                                      /* hasten hunger */
        if (hunger_state == 0) {
            if (TIMER_HUNGER.when < 201)
                TIMER_HUNGER.when = moves + 2;
            else
                TIMER_HUNGER.when -= 200;
        }
        break;
    case 8:
        start_timer(300, NULL, 0, NULL, &slow_poison_slot);
        break;
    case 9:
    default:
        break;
    }
}

/* ------------------------------------------------------------------------------------------
 * HACK= options
 * ---------------------------------------------------------------------------------------- */

static char *plname_heap;                       /* last name we allocated (never free the static default) */
static const char *istring;                     /* "istring=" canned shop input (EXE DS:129a) */

/* EXE f5012: parse one option word (from the HACK environment variable or the 'options' command). */
void doset1(char *opt)
{
    int on;
    char *val;

    on = 1;
    if (strncmp(opt, "no", 2) == 0) {
        opt += 2;
        on = 0;
    }
    if (strcmp(opt, "passgo") == 0) {
        opt_passgo_flag = on;
    } else if (strcmp(opt, "clear") == 0) {
        opt_clear_flag = on;
    } else if (strcmp(opt, "take") == 0) {
        opt_take_flag = on;
    } else if (strcmp(opt, "takeask") == 0) {
        opt_takeask_flag = on;
    } else if (strcmp(opt, "list") == 0) {
        opt_list_flag = on;
    } else if (strncmp(opt, "name=", 5) == 0 || strncmp(opt, "name ", 5) == 0) {
        size_t len;
        val = opt + 5;
        len = strlen(val);
        if (len > 0x27)
            val[0x27] = 0;
        if (plname_heap != NULL && plname == plname_heap)
            free(plname_heap);
        plname_heap = alloc((unsigned)strlen(val) + 1);
        strcpy(plname_heap, val);
        plname = plname_heap;
    } else if (strncmp(opt, "keys=", 5) == 0 || strncmp(opt, "keys ", 5) == 0) {
        loadkeys(opt + 5);
    } else if (strncmp(opt, "istring=", 8) == 0 || strncmp(opt, "istring ", 8) == 0) {
        istring = opt + 8;
    } else if (u_hp != 0) {                      /* unknown option while playing: show settings */
        pline("Set:  %spassgo  %sclear  %stake  %stakeask  %slist",
              opt_passgo_flag ? "" : "no", opt_clear_flag ? "" : "no",
              opt_take_flag ? "" : "no", opt_takeask_flag ? "" : "no",
              opt_list_flag ? "" : "no");
        if (plname != NULL)
            pline("name=%s", plname);
    }
}

/* ------------------------------------------------------------------------------------------
 * Hunger, regeneration, stats, rust, level loss
 * ---------------------------------------------------------------------------------------- */

/* EXE f5414: hunger timer fired. */
void gethungry(void)
{
    int delay;

    switch (hunger_state) {
    case 0:
        pline("You are beginning to feel hungry");
        delay = (hunger_quick == 0 && hunger_ring == 0) ? 400 : 200;
        TIMER_HUNGER.when = moves + (unsigned)delay;
        break;
    case 1:
        pline("You are beginning to feel weak.");
        delay = (hunger_quick == 0 && hunger_ring == 0) ? 400 : 200;
        TIMER_HUNGER.when = moves + (unsigned)delay;
        losestr(1);
        break;
    case 2:
    case 3:
        pline("You faint from lack of food.");
        multi = -20;
        {
            unsigned base = moves;
            int r = rn1(5, 2);
            TIMER_HUNGER.when = base + 0x14 + (unsigned)r;
        }
        break;
    }
    if (hunger_state < 3) {
        hunger_state++;
        redraw_flags |= 0x100;
    } else if (rn2(25) == 0) {
        u_hp = -1;
        pline("You die of starvation.");
        killer = "lack of food";
    }
}

/* EXE f5500 (was regen_hp): hit point regeneration timer; reschedules itself (timers[1]). */
void regen_hp(void)
{
    int delay;

    if (hunger_ring == 0) {
        delay = ((unsigned)u_lev < 10) ? u_lev * -2 + 22 : 3;
        TIMER_REGEN.when = moves + (unsigned)delay;
    } else {
        TIMER_REGEN.when = moves + 1;
    }
    if (u_hp < 1)
        return;
    if (u_hp < u_hpmax) {
        redraw_flags |= 4;
        if ((unsigned)u_lev < 10) {
            u_hp = u_hp + 1;
        } else {
            int r = rnd(u_lev - 9);
            int hp = u_hp;
            int mx = u_hpmax;
            u_hp = r + hp;
            if (mx < r + hp)
                u_hp = mx;
        }
    }
}

/* strength-indexed tables at DS:11bf / 11f5 / 122b (index 0..26) */
static const short str_dmg_tab[27] = { 0, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 3, 3, 3, 3, 3, 3, 4, 5, 6 };
static const short str_hit_tab[27] = { 0, -3, -2, -2, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3 };
static const short str_wt_tab[27]  = { 0, 200, 250, 300, 350, 400, 450, 500, 550, 600, 650, 700, 750, 800, 850, 975,
                                       1100, 1225, 1350, 1475, 1600, 1725, 1850, 1975, 2100, 2225, 2350 };

/* EXE f5584 (was setup_you): recompute strength-derived values after a stat change. */
void setup_you(void)
{
    int lev = u_lev;
    int s;

    redraw_flags |= 0x10;
    if (u_str < 1)
        u_str = 1;
    else if (u_str > 0x1a)
        u_str = 0x1a;
    if (u_strmax < 0x1b) {
        if (u_strmax < 1)
            u_strmax = 1;
    } else {
        u_strmax = 0x1a;
    }
    s = u_str;
    u_hitbonus = lev - 1;
    u_hitbonus = lev - 1 + str_hit_tab[s];
    u_dmgbonus = str_dmg_tab[s];
    u_wtmax = str_wt_tab[s];
    if (uleft != NULL && uleft->otyp == 0x0e)
        u_dmgbonus += (short)uleft->ofl >> 10;
    if (uright != NULL && uright->otyp == 0x0e)
        u_dmgbonus += (short)uright->ofl >> 10;
}

/* EXE f5639: rust some armor.  Returns 1 if nothing could rust. */
int rust(void)
{
    struct obj *arm = uarm;
    struct obj *shield = uarms;
    struct obj *target;

    if (arm == NULL || arm->otyp == 2 || (int)arm->otyp + ((short)arm->ofl >> 10) < 2)
        arm = NULL;
    if (shield == NULL || ((short)shield->ofl >> 10) < 0)
        shield = NULL;
    target = arm;
    if (target == NULL)
        target = shield;
    if (target != NULL && shield != NULL) {
        if (rn2(2) != 0)
            target = shield;
    }
    if (target == NULL)
        return 1;
    pline("Your %s rusts!", target == uarm ? "armor" : "shield");
    obj_enchant_minus(target);                             /* enchantment -1 */
    u_ac -= 1;
    redraw_flags |= 0x20;
    return 0;
}

/* EXE f56f4 (was losexp): lose an experience level. */
void losexp(void)
{
    int r = rnd(9);
    int oldlev;
    unsigned newlev;

    u_hp -= r;
    u_hpmax -= r;
    oldlev = u_lev;
    newlev = (unsigned)(oldlev - 1);
    u_hitbonus -= 1;
    u_lev = (int)newlev;
    if (newlev < 2)
        u_nextexp = 5;
    else
        u_nextexp = (short)((1u << (((unsigned)oldlev - 3u) & 0x1f)) * 15u);   /* 16-bit wrap as in the EXE */
    redraw_flags |= 0xcc;
    pline("Goodbye level %d.", u_lev + 1);
}

/* EXE f5752: the 'shell' command. */
void doshell(void)
{
    port_cls();                                  /* EXE f4ef39 */
    port_shell();
    doredraw();
}

/* ------------------------------------------------------------------------------------------
 * Teleport
 * ---------------------------------------------------------------------------------------- */

static int pos_in_mons(pos_t p)
{
    const struct monst *m;
    for (m = fmon; m; m = m->nmon) if (m->mpos == p) return 1;
    return 0;
}

static int pos_in_gens(pos_t p, const struct gen *g)
{
    for (; g; g = g->ngen) if (g->gpos == p) return 1;
    return 0;
}

static int pos_in_objs(pos_t p)
{
    const struct obj *o;
    for (o = fobj; o; o = o->nobj) if (o->opos == p) return 1;
    return 0;
}

/* EXE f5881 (was teleds_random): put you on a random free floor spot (not in a shop room). */
void teleds_random(void)
{
    pos_t cell;
    struct room *room = NULL;
    int x, y;

    do {
        x = rn2(80);
        y = rn2(23);
        cell = XY2POS(x, y);
        if ((levl[cell].fl & 7) != 0)
            room = roomat(cell);
    } while ((levl[cell].fl & 7) < 4
             || pos_in_mons(cell)
             || pos_in_gens(cell, ftrap)
             || pos_in_gens(cell, fgold)
             || pos_in_objs(cell)
             || (room != NULL && room->fl != 0));
    u_pos = cell;
    u_oldx = x;
    u_oldy = y;
    u_room = room;
    vision_on();
}

/* EXE f582b (was tele): teleport the hero (the old label "tele" is wrong). */
void tele(void)
{
    int was_swallowed;

    if (no_teleport != 0) {
        pline("You have a strange feeling, but it passes.");
        return;
    }
    vision_off(u_pos, 1);
    u_stuck = NULL;
    was_swallowed = u_swallowed;
    if (was_swallowed != 0)
        u_swallowed = 0;
    u_trapped = 0;
    teleds_random();
    if (was_swallowed != 0)
        doredraw();
}

/* ------------------------------------------------------------------------------------------
 * Start-of-game shop
 * ---------------------------------------------------------------------------------------- */

struct shopitem {                                /* 8 bytes at DS:14c8, a..z then A..F */
    const char *name;
    char olet;
    unsigned char otyp;
    unsigned short price;
    unsigned short ofl;
};

static const struct shopitem shoptab[32] = {
    { "splint mail      ", '[', 6, 80, 0x1 },  /* DS:14c8 */
    { "chain mail\r\n", '[', 5, 75, 0x1 },  /* DS:14d0 */
    { "scale mail       ", '[', 4, 45, 0x1 },  /* DS:14d8 */
    { "ring mail\r\n", '[', 3, 30, 0x1 },  /* DS:14e0 */
    { "leather armor     ", '[', 2, 5, 0x1 },  /* DS:14e8 */
    { "a shield\r\n\r\n", '[', 0, 10, 0x23 },  /* DS:14f0 */
    { "a sling           ", ')', 12, 1, 0x1 },  /* DS:14f8 */
    { "30 sling bullets\r\n", ')', 1, 1, 0x1e },  /* DS:1500 */
    { "a bow            ", ')', 11, 15, 0x1 },  /* DS:1508 */
    { "12 arrows\r\n", ')', 0, 1, 0xc },  /* DS:1510 */
    { "a crossbow       ", ')', 13, 20, 0x1 },  /* DS:1518 */
    { "10 crossbow bolts\r\n", ')', 2, 1, 0xa },  /* DS:1520 */
    { "4 darts           ", ')', 3, 1, 0x4 },  /* DS:1528 */
    { "a dagger\r\n", ')', 9, 2, 0x1 },  /* DS:1530 */
    { "a hand axe        ", ')', 5, 1, 0x1 },  /* DS:1538 */
    { "a mace\r\n", ')', 4, 8, 0x1 },  /* DS:1540 */
    { "a flail           ", ')', 6, 3, 0x1 },  /* DS:1548 */
    { "a long sword\r\n", ')', 7, 15, 0x1 },  /* DS:1550 */
    { "a spear           ", ')', 10, 3, 0x1 },  /* DS:1558 */
    { "a two-handed sword\r\n\r\n", ')', 8, 30, 0x1 },  /* DS:1560 */
    { "a tinderbox       ", '"', 3, 1, 0x1 },  /* DS:1568 */
    { "a lantern\r\n", '"', 4, 7, 0x1 },  /* DS:1570 */
    { "20 torches        ", '"', 5, 1, 0x14 },  /* DS:1578 */
    { "a flask of oil\r\n", '"', 6, 1, 0x1 },  /* DS:1580 */
    { "a mirror         ", '"', 1, 10, 0x1 },  /* DS:1588 */
    { "a cross\r\n\r\n", '"', 2, 2, 0x1 },  /* DS:1590 */
    { "a food ration    ", '%', 0, 1, 0x1 },  /* DS:1598 */
    { "a random food\r\n\r\n", '%', 1, 5, 0x1 },  /* DS:15a0 */
    { "a random potion  ", '!', 255, 18, 0x1 },  /* DS:15a8 */
    { "a random scroll\r\n", '?', 255, 36, 0x1 },  /* DS:15b0 */
    { "a random staff   ", '/', 255, 75, 0x1 },  /* DS:15b8 */
    { "a random ring\r\n", '=', 255, 100, 0x1 },  /* DS:15c0 */
};

/* EXE f5e13: list the purchasable items, lettered a..z then A.. */
void buyitem(void)
{
    char letter = 'a';
    const struct shopitem *it;
    int i;

    for (i = 0; i < 32; i++) {
        it = &shoptab[i];
        con_printf("%c - %d gp for %s", letter, it->price, it->name);
        if (letter == 'z')
            letter = 'A';
        else
            letter++;
    }
    dputs("\r\r\nType 'Q' to start game.");
}

/* EXE f5e6d (was shop_getchar): next input character for the shop menu.  Reads from the istring=
 * option when present, else from an echoed, line-buffered keyboard line (backspace edits). */
int shop_getchar(void)
{
    int k;
    unsigned char c;

    if (istring != NULL) {
        if (*istring == '\0') {
            istring = NULL;
            return '\n';
        }
        return (unsigned char)*istring++;
    }
    if (gv_1660 == NULL)
        gv_1660 = linebuf;
    c = (unsigned char)*gv_1660;
    if (c != 0) {
        gv_1660++;
        return c;
    }
    gv_1660 = linebuf;
    for (;;) {
        k = port_getkey();
        if (k == 0x7f || k == 0x08) {
            if (gv_1660 != linebuf) {
                port_puts("\b \b");
                gv_1660--;
            }
        } else if (k == 0x0a || k == 0x0d) {
            port_putch('\r');
            port_putch('\n');
            *gv_1660++ = '\n';
            *gv_1660 = 0;
            gv_1660 = linebuf;
            c = (unsigned char)*gv_1660++;
            return c;
        } else {
            port_putch(k);
            *gv_1660++ = (char)k;
        }
    }
}

/* Read one shop command: optional decimal count (default 1) then a key.  A bare
 * newline re-prompts, '?' lists the items, carriage returns are ignored.  (EXE inline code in f5949.) */
static int shop_command(int *qty)
{
    int c, q;

    for (;;) {
        for (;;) {
            do {
                q = 1;
                c = shop_getchar();
                if (c == -1)
                    c = 'Q';
                if (c > 0x2f && c < 0x3a) {
                    for (;;) {
                        q = c - '0';
                        c = shop_getchar();
                        if (c < '0' || c > '9')
                            break;
                        c = q * 10 + c;          /* sic: the '0' bias is removed on the next pass */
                    }
                }
            } while (c == '\r');
            if (c != '\n')
                break;
            con_printf("%d gp.  Buy What?  ", (int)u_gold);
        }
        if (c != '?')
            break;
        buyitem();
    }
    *qty = q;
    return c;
}

/* make one purchased object, wear/wield it if the slot is free, and put it in the inventory */
static void shop_give(const struct shopitem *it)
{
    struct obj *obj = alloc(sizeof *obj);
    struct obj *p, *prev;

    obj->otyp = it->otyp;
    obj->ofl = it->ofl;
    obj->olet = it->olet;
    switch (obj->olet) {
    case '%':
        if (it->otyp == 1)
            obj->otyp = (unsigned char)rn1(9, 2);
        break;
    case '!': {
        int t = rn2(18);
        obj->otyp = (unsigned char)t;
        objdisc[t] |= 1;
        break;
    }
    case '?': {
        int t = rn2(18);
        obj->otyp = (unsigned char)t;
        objdisc[t] |= 2;
        break;
    }
    case '/': {
        int t = rn2(18);
        int v;
        obj->otyp = (unsigned char)t;
        objdisc[t] |= 4;
        v = (t < 4) ? rn1(12, 20) : rn1(5, 4);
        obj->ofl = (unsigned short)(((obj->ofl & 0x3ff) | ((unsigned)v << 10)) | 0x100);
        break;
    }
    case '"':
        if (obj->otyp == 5)
            obj->ofl = (unsigned short)((obj->ofl & 0xff) | 0x1e00);
        break;
    case '=': {
        int t = rn2(18);
        obj->otyp = (unsigned char)t;
        objdisc[t] |= 8;
        if (t <= 4) {
            obj->ofl |= 0x200;
        } else if (t > 13) {
            int v = (t == 0x11) ? rn1(5, 3) : rnd(3);
            obj->ofl |= 0x100;
            if (rn2(3) == 0) {
                v = -v;
                obj->ofl |= 0x200;
            }
            obj->ofl = (unsigned short)((obj->ofl & 0x3ff) | ((unsigned)v << 10));
        }
        break;
    }
    case ')':
    case '[':
        if (rn2(25) == 0) {
            obj->ofl &= 0x3ff;
            obj->ofl |= (unsigned short)(rnd(3) << 10);
        } else if (rn2(12) == 0) {
            obj->ofl &= 0x3ff;
            obj->ofl |= (unsigned short)((unsigned)(-rnd(3)) << 10);
            obj->ofl |= 0x200;
        }
        obj->ofl |= 0x100;
        if (obj->olet == ')') {
            if (uwep == NULL)
                uwep = obj;
        } else if (obj->otyp != 0) {
            if (uarm == NULL) {
                u_ac += obj->otyp + ((short)obj->ofl >> 10);
                uarm = obj;
            }
        } else if (uarms == NULL) {
            u_ac += ((short)obj->ofl >> 10) + 2;
            uarms = obj;
        }
        break;
    default:
        break;
    }
    u_wtcur += obj_weight(obj);

    /* insert into the inventory sorted by class letter, merging stacks */
    if (invent == NULL || obj->olet < invent->olet) {
        obj->nobj = invent;
        invent = obj;
        return;
    }
    prev = p = invent;
    for (;;) {
        if (merged(p, obj)) {
            obj_add_count(p, obj->ofl & 0x3f);
            free(obj);
            return;
        }
        if (p->olet > obj->olet) {
            prev->nobj = obj;
            obj->nobj = p;
            return;
        }
        if (p->nobj == NULL) {
            p->nobj = obj;
            obj->nobj = NULL;
            return;
        }
        prev = p;
        p = p->nobj;
    }
}

/* EXE f5949: the start-of-game purchase menu. */
void startshop(void)
{
    int n, qty, c;
    const struct shopitem *it;
    unsigned cost;

    n = d(5, 4);
    u_gold = (unsigned)(n * 10);
    con_printf("You have %d gp.\r\n", n * 10);
    if (opt_list_flag != 0) {
        dputs("You can buy the following:\r\n");
        buyitem();
    }
    if (istring == NULL)
        con_printf("%d gp.  Buy What?  ", (int)u_gold);

    for (;;) {
        c = shop_command(&qty);
        if (c == 'Q')
            return;
        if (c >= 'A' && c <= 'F') {
            it = &shoptab[26 + (c - 'A')];
        } else if (c >= 'a' && c <= 'z') {
            it = &shoptab[c - 'a'];
        } else {
            con_printf("You can't buy a '%c'\r\n", c);
            continue;
        }
        cost = (unsigned)(unsigned short)(it->price * qty);
        if (u_gold < cost) {
            con_printf("You can't afford %d '%c'.\r\n", qty, c);
            continue;
        }
        u_gold -= cost;
        while (qty-- != 0)
            shop_give(it);
        if (u_gold == 0)
            return;
    }
}
