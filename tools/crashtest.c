/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* crashtest.c -- situations that used to crash, hang or read freed memory (analysis/NOTES_integration.md, item 16).  Each case sets the
 * state up directly, calls the game's own functions and runs in its own process, built with the sanitizers.
 * Build and run: make crashtest   (one case: ./crashtest NAME) */
#include "config.h"          /* first: feature-test macros under strict -std=c99 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "hack.h"
#include "hack.cmd.h"
#include "hack.obj.h"
#include "hack.misc.h"
#include "hack.lev.h"
#include "hack.mon.h"
#include "hack.move.h"
#include "hack.inv.h"
#include "hack.pri.h"
#include "hack.save.h"
#include "port.h"
#undef main            /* the Makefile renamed the game's main() to game_main for this build */

#define NEED(cond) do { if (!(cond)) { fprintf(stderr, "line %d: %s is false\n", __LINE__, #cond); exit(1); } } while (0)

/* what the keyboard delivers: s, then n spaces */
static void keys(const char *s, int n)
{
    int p[2];

    if (pipe(p) != 0 || write(p[1], s, strlen(s)) < 0)
        exit(1);
    while (n-- > 0)
        if (write(p[1], " ", 1) != 1)
            exit(1);
    close(p[1]);
    dup2(p[0], 0);
    close(p[0]);
}

static struct obj *give(char olet, int otyp, int ofl)
{
    struct obj *o = alloc(sizeof *o), **q = &invent;

    o->olet = olet;
    o->otyp = (unsigned char)otyp;
    o->ofl = (unsigned short)ofl;
    while (*q != NULL)
        q = &(*q)->nobj;
    *q = o;
    u_wtcur += obj_weight(o);
    return o;
}

/* one lit room with the hero in the middle */
static void one_room(void)
{
    int x, y;

    memset(levl, 0, sizeof levl);
    memset(rooms, 0, sizeof rooms);
    for (x = 10; x <= 30; x++)
        for (y = 5; y <= 15; y++) {
            int edge = (x == 10 || x == 30) + (y == 5 || y == 15);
            levl[XY2POS(x, y)].fl = (unsigned char)((edge == 2 ? CT_CORNER : edge ? CT_WALL : CT_ROOM) | CF_LIT);
            levl[XY2POS(x, y)].scrsym = edge ? G_HWALL : G_FLOOR;
        }
    rooms[0].lx = 10; rooms[0].hx = 30; rooms[0].ly = 5; rooms[0].hy = 15;
    rooms[1].rtype = ROOM_END;
    nroom = 1;
    fmon = NULL; fobj = NULL; fgold = NULL; ftrap = NULL;
    u_stuck = NULL; u_swallowed = 0;
    u_pos = XY2POS(20, 10);
    u_room = &rooms[0];
    u_lev = 1; u_hp = u_hpmax = 20000; u_str = u_strmax = 14;
    dlevel = 3; maze_level = 25; moves = 10;
    setup_you();
    pos2xy(u_pos);
    u_oldx = cx; u_oldy = cy;
    vision_on();
}

static struct monst *put(const struct permonst *pm, pos_t p)
{
    struct monst *m = makemon(pm);

    m->mpos = p;
    m->mmode = 0;
    m->mhp = m->orig_hp = 500;
    mon_display(m);
    return m;
}

static void step(int dir)
{
    u_dir = dir;
    domove(NULL);
}

/* ---- the cases ---- */
static void timer_table_full(void)
{
    int i;
    for (i = 0; i < NTIMER + 1; i++)
        start_timer(100, NULL, 0, NULL, NULL);
}

static void long_shop_line(void)
{
    char line[3000];
    memset(line, 'm', sizeof line);
    strcpy(line + sizeof line - 4, "\nQ\n");
    keys(line, 0);
    startshop();
}

static void shop_count(void)
{
    keys("99999999999999g\n65536g\nQ\n", 0);
    startshop();
    NEED(invent == NULL);
}

static void typed_counts(void)
{
    int i;
    one_room();
    for (i = 0; i < 12; i++) { last_key = '9'; donumber(NULL); }
    NEED(multi > 0);
    multi = 0;
    keys("99999999999\r", 20);
    dodrop(give(')', WP_SLING_BULLET, 30));
    NEED(fobj == NULL);
}

static int may_exit;         /* this case ends with the game */
static void left_early(void) { _exit(may_exit ? 0 : 3); }   /* otherwise exit() means that the case ran out of keys */

static void no_killer(void) { one_room(); killer = NULL; may_exit = 1; done("died"); }

static void grabbed_on_stairs(void)
{
    int i;
    for (i = 0; i < 40; i++) {
        one_room();
        keys("", 400);
        xdnstair = u_pos;
        xupstair = u_pos + 40;
        put(&mon[4][1], u_pos + 1);                  /* giant bear: it may grab you in the monster pass before you leave */
        dodown(NULL);
        NEED(u_stuck == NULL && dlevel == 4);
        delete_levelfiles();
        unlink("level.3");
        unlink("level.4");
    }
}

static void holder_destroyed(void)
{
    one_room();
    u_stuck = put(&mon[4][1], u_pos + 1);
    keys("\r\r\r\r\r\r", 100);                      /* no name for the scroll */
    doread(give('?', SC_DESTROY_MONSTERS, 1));
    movemon();
    step(DIR_W);
    NEED(u_stuck == NULL);
}

static void swallower_destroyed(void)
{
    int i;
    one_room();
    u_stuck = put(&mon[2][6], u_pos);
    u_swallowed = 1;
    keys("\r\r\r\r\r\r", 400);
    doread(give('?', SC_DESTROY_MONSTERS, 1));
    movemon();
    for (i = 0; i < 50; i++) step(i & 1 ? DIR_W : DIR_E);
    NEED(u_swallowed == 0);
}

static void armor_stolen(int removing)
{
    int i, stolen = 0;
    for (i = 0; i < 1500; i++) {
        struct obj *o;
        one_room();
        invent = NULL; uarm = NULL; u_ac = 0; multi = 0;
        if (i % 100 == 0) keys("", 4000);
        o = give('[', AR_CHAIN, 1);
        put(&mon[2][2], u_pos + 1);                  /* robber */
        if (removing) { uarm = o; u_ac = 5; doremove(NULL); } else dowear(o);
        if (invent == NULL) { stolen++; NEED(uarm == NULL && u_ac == 0); }
    }
    NEED(stolen > 0);
}
static void armor_stolen_wear(void) { armor_stolen(0); }
static void armor_stolen_remove(void) { armor_stolen(1); }

static void throw_twice(void)
{
    int i;
    one_room();
    put(&mon[4][1], u_pos + 2);
    u_dir = DIR_S;
    u_tohit = 30;
    give(')', WP_DART, 20);
    for (i = 0; i < 15 && invent != NULL; i++) dothrow(invent);
    invent = NULL;
    give('%', FD_APPLE, 10);
    for (i = 0; i < 9; i++) dothrow(invent);
}

static void invisible_drop(void)
{
    one_room();
    u_invisible = -1;
    dodrop(give('%', FD_RATION, 1));
    dodrop(give('%', FD_RATION, 1));
    NEED(fobj != NULL && (fobj->ofl & OF_QUANMASK) == 2);
}

static void invisible_archer(void)
{
    int i;
    struct monst *m;
    one_room();
    u_invisible = -1;
    u_ac = 18;
    m = put(&mon[1][4], u_pos + 3);                  /* orc */
    for (i = 0; i < 60; i++) { m->mpos = u_pos + 3; m->mmode = 0; moves++; movemon(); }
}

static void cursed_archer(void)
{
    int i;
    struct monst *m;
    struct obj *o;
    one_room();
    m = put(&mon[1][4], u_pos + 3);
    for (o = m->minvent; o != NULL; o = o->nobj) set_spe(o, -3);
    for (i = 0; i < 40; i++) { m->mpos = u_pos + 3; m->mmode = 0; moves++; movemon(); }
}

static void map_edge(void)
{
    int i;
    struct obj *o;
    one_room();
    u_pos = XY2POS(8, 10);
    levl[u_pos].fl = CT_CORR;
    u_room = NULL;
    o = give('/', WA_DIGGING, 1);
    set_spe(o, 8);
    keys("hhhh", 900);
    dozap(o);
    u_lamps = 1;
    for (i = 0; i < 9; i++) step(DIR_W);
    step(DIR_N);
}

static void drained_to_level_0(void) { one_room(); u_lev = 0; killed(put(&mon[0][0], u_pos + 1)); }

static void tough_guard(void)
{
    struct monst *m;
    one_room();
    mon_extra[2].mhd = 18;
    m = put(&mon_extra[2], u_pos + 1);
    m->mhp--;
    movemon();
}

static void maze_flight(void)
{
    struct monst *m;
    one_room();
    nroom = 0;                                       /* the maze: no rooms, but the old rectangles are still there */
    u_room = &rooms[0];
    levl[XY2POS(50, 10)].fl = CT_CORR;
    m = put(&mon[0][0], XY2POS(50, 10));
    m->mmode = MSTAT_FLEE;
    mtmp = m;
    m_goal();
}

static void maze_faker(void)
{
    one_room();
    xdnstair = 0;
    fgold = alloc(sizeof *fgold);
    fgold->gpos = u_pos + 2;
    fgold->amount = 5;
    put(&mon[1][0], u_pos + 2);
    makemon(&mon[5][2]);
}

static struct monst *shop(void)
{
    struct monst *s = put(&mon_extra[1], u_pos + 3);
    shopkeeper = s;
    shop_room = &rooms[0];
    rooms[0].rtype = ROOM_SHOP;
    rooms[0].doors[0] = shop_door = XY2POS(10, 10);
    shk_name = "Fred";
    shk_type = "Food Mart";
    u_inshop = 1;
    return s;
}

static void stolen_unpaid(void)
{
    struct monst *r;
    struct obj *o, *q;
    one_room();
    shop();
    mkobj('[');
    fobj->opos = u_pos;
    pickup();
    NEED(invent != NULL && shop_bill != NULL);
    o = invent;
    r = put(&mon[2][2], u_pos + 1);
    mtmp = r;
    steal();
    r->mpos = u_pos;
    killed(r);
    pickup();
    keys("yyyyyy", 50);
    u_gold = 60000;
    dopay(NULL);
    for (q = invent; q != NULL && q != o; q = q->nobj)   /* still yours, and not freed by paying for it */
        ;
    NEED(q != NULL && q->olet == '[' && shop_bill == NULL);
}

static void shopkeeper_exploded(void)
{
    one_room();
    delmon(shop());
    NEED(shopkeeper == NULL && u_inshop == 0);
    savelev();
}

static void failed_save(void)
{
    one_room();
    put(&mon[0][0], u_pos + 1);
    mkdir(HACK_SAVEFILE, 0755);
    NEED(port_savegame() != 0);
    rmdir(HACK_SAVEFILE);
    NEED(fmon != NULL);
}

/* genocide, a tougher guard, more than 32767 gold and a used-up unpaid item survive a save */
static void save_keeps(void)
{
    struct obj *o;
    one_room();
    xupstair = u_pos;
    shop()->mgold = 40000;
    mon[0][1].mlet = 0;
    mon_extra[2].mhd = 17;
    o = give('%', FD_APPLE, 1);
    addtobill(o);
    useup(o);
    NEED(invent == NULL && shop_bill != NULL);
    NEED(port_savegame() == 0);
    mon[0][1].mlet = 'x';
    mon_extra[2].mhd = 15;
    shop_bill = NULL;
    NEED(lib_check_savefile() == 0);
    NEED(mon[0][1].mlet == 0 && mon_extra[2].mhd == 17);
    NEED(shopkeeper != NULL && shopkeeper->mgold == 40000);
    NEED(shop_bill != NULL && shop_bill->obj->olet == '%' && shop_bill->obj->otyp == FD_APPLE);
}

/* a truncated save must not change the new game */
static void truncated_save(void)
{
    one_room();
    u_gold = 1234;
    NEED(port_savegame() == 0);
    NEED(truncate(HACK_SAVEFILE, 400) == 0);
    u_gold = 0;
    u_lev = 1;
    NEED(lib_check_savefile() == 1);
    NEED(u_gold == 0);
}

static const struct { const char *name; void (*fn)(void); } cases[] = {
    {"timer_table_full", timer_table_full}, {"long_shop_line", long_shop_line}, {"shop_count", shop_count},
    {"typed_counts", typed_counts}, {"no_killer", no_killer}, {"grabbed_on_stairs", grabbed_on_stairs},
    {"holder_destroyed", holder_destroyed}, {"swallower_destroyed", swallower_destroyed},
    {"armor_stolen_wear", armor_stolen_wear}, {"armor_stolen_remove", armor_stolen_remove}, {"throw_twice", throw_twice},
    {"invisible_drop", invisible_drop}, {"invisible_archer", invisible_archer}, {"cursed_archer", cursed_archer},
    {"map_edge", map_edge}, {"drained_to_level_0", drained_to_level_0}, {"tough_guard", tough_guard},
    {"maze_flight", maze_flight}, {"maze_faker", maze_faker}, {"stolen_unpaid", stolen_unpaid},
    {"shopkeeper_exploded", shopkeeper_exploded}, {"failed_save", failed_save}, {"save_keeps", save_keeps},
    {"truncated_save", truncated_save},
};

int main(int argc, char **argv)
{
    char dir[] = "/tmp/crashtest.XXXXXX";
    size_t i;
    int bad = 0, run = 0;

    if (mkdtemp(dir) == NULL || chdir(dir) != 0)
        return 1;
    unsetenv("HACKDIR");
    for (i = 0; i < ARRAY_LEN(cases); i++) {
        pid_t pid;
        int st = 0;

        if (argc > 1 && strcmp(argv[1], cases[i].name) != 0)
            continue;
        run++;
        fflush(stderr);
        pid = fork();
        if (pid == 0) {
            if (freopen("/dev/null", "w", stdout) == NULL)
                _exit(1);
            atexit(left_early);
            alarm(60);                               /* a hang is a failure */
            rng_seed = 77;
            keys("", 4000);
            cases[i].fn();
            fflush(stderr);
            _exit(0);
        }
        if (pid < 0 || waitpid(pid, &st, 0) < 0 || st != 0) {
            fprintf(stderr, "FAILED: %s (%s %d)\n", cases[i].name, WIFSIGNALED(st) ? "signal" : "status",
                    WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
            bad++;
        }
        unlink("hack.sav"); unlink("hack.lst"); unlink("level.3"); unlink("level.4");
    }
    if (chdir("/") == 0)
        rmdir(dir);
    fprintf(stderr, "crashtest: %d cases, %d failed\n", run, bad);
    return bad != 0;
}
