/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* hack.save.c -- save and restore of a game in progress (replaces the EXE's library routines
 * f5a4 / f5d1, which dumped the whole data segment to hack.sav with DOS calls).
 *
 * Layout of hack.sav (all integers are 32-bit little endian, so the file does not depend on the
 * host's int size or byte order):
 *   magic, number of scalars, the scalar globals (save_scalars.h), objknown[], player name,
 *   the four "called" name tables, the four shuffled appearance tables (as indices), the
 *   inventory (with which items are wielded/worn), the timers, the shop bill.
 * The current level is written to level.N by savelev() before the file is made, exactly as the
 * stair commands do; restoring reads it back with getlev().
 */
#include "hack.h"
#include "hack.cmd.h"
#include "hack.misc.h"
#include "hack.lev.h"
#include "hack.move.h"
#include "hack.inv.h"
#include "hack.pri.h"
#include "hack.save.h"
#include "port.h"
#include <stdint.h>

#include "save_scalars.h"

/* the appearances in their original order (potion_app_p etc. are shuffled when a game starts); a save file
 * records each shuffled entry as its index in these */
static const char *const potion_app_init[NOBJ] = {"ebony", "magenta", "clear", "emerald", "ruby", "swirly", "white", "yellow", "purple", "puce", "pink", "smokey", "glowing", "bubbly", "orange", "violet", "grey", "light green"};
static const char *const scroll_app_init[NOBJ] = {"Velox Neb", "Temov", "Garven Deh", "Zelgo Mer", "Andova Begarin", "Elam Ebow", "Kernod Wel", "Tharr", "Venzar Borgavve", "Elbib Yloh", "Verr Yed Horre", "Juyed Awk Yacc", "Hackem Muche", "Lep Gex Ven Zea", "Daiyen Fooels", "Afkpu Zejotydin", "Amgems Slak", "Orkael"};
static const char *const wand_app_init[NOBJ] = {"oak", "ash", "pine", "maple", "balsa", "steel", "aluminum", "iron", "brass", "silver", "copper", "ebony", "runed", "short", "curved", "marble", "ivory", "bone"};
static const char *const ring_app_init[NOBJ] = {"opal", "blackened", "ivory", "granite", "silver", "ruby", "jade", "diamond", "copper", "gold", "shining", "tiger eye", "agate", "moonstone", "sapphire", "pearl", "topaz", "black onyx"};

static int sfd;
static int save_failed;

static void w32(int32_t v)
{
    unsigned char b[4];
    b[0] = (unsigned char)v; b[1] = (unsigned char)(v >> 8);
    b[2] = (unsigned char)(v >> 16); b[3] = (unsigned char)(v >> 24);
    if (port_write(sfd, b, 4) != 4)
        save_failed = 1;
}

static int32_t r32(void)
{
    unsigned char b[4] = {0, 0, 0, 0};
    if (port_read(sfd, b, 4) != 4)
        save_failed = 1;
    return (int32_t)((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24);
}

static void wstr(const char *s)
{
    int n = s ? (int)strlen(s) : -1;
    w32(n);
    if (n > 0 && port_write(sfd, s, (unsigned)n) != n)
        save_failed = 1;
}

/* returns a heap string (never freed: names live for the rest of the game) or NULL */
static char *rstr(void)
{
    int n = r32();
    char *s;
    if (n < 0 || n > 4096)
        return NULL;
    s = alloc((unsigned)n + 1);
    if (n > 0 && port_read(sfd, s, (unsigned)n) != n)
        save_failed = 1;
    return s;
}

/* ---- tables of things that cannot be stored as raw pointers ---- */
static const timer_fn_t timer_fns[] = {      /* the index is what the save file records */
    NULL, timer_vision_on, lamp_tick, timer_losestr, timer_show_you,
    room_explode, room_boulder, room_summon, room_slide_walls,
    gethungry, regen_hp,                       /* 9, 10: added later; older save files simply lack these two timers */
};

static int obj_index(const struct obj *list, const struct obj *o)   /* 1-based, 0 = not found */
{
    int i = 1;
    for (; list != NULL; list = list->nobj, i++)
        if (list == o)
            return i;
    return 0;
}

static struct obj *obj_at_index(struct obj *list, int idx)
{
    for (; list != NULL && idx > 1; list = list->nobj)
        idx--;
    return idx >= 1 ? list : NULL;
}

static int scalar_index(const int *p)
{
    size_t i;
    for (i = 0; i < N_SAVE_SCALARS; i++)
        if (save_scalars[i].as_int == p)
            return (int)i;
    return -1;
}

static int scalar_get(size_t i)
{
    const struct save_scalar *s = &save_scalars[i];
    return s->as_int != NULL ? *s->as_int : (int)*s->as_unsigned;
}

static void scalar_set(size_t i, int v)
{
    const struct save_scalar *s = &save_scalars[i];
    if (s->as_int != NULL)
        *s->as_int = v;
    else
        *s->as_unsigned = (unsigned)v;
}

static int appearance_index(const char *s, const char *const *init, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (init[i] == s)
            return i;
    return -1;
}

static void put_appearance(const char *const *cur, const char *const *init)
{
    int i;
    for (i = 0; i < 18; i++)
        w32(appearance_index(cur[i], init, 18));
}

static void get_appearance(const char **cur, const char *const *init)
{
    int i, k;
    for (i = 0; i < 18; i++) {
        k = r32();
        cur[i] = (k >= 0 && k < 18) ? init[k] : init[i];
    }
}

/* monster template i: mon[][] and then mon_extra[] (vampire bat, shopkeeper, guard) */
static struct permonst *template_at(size_t i)
{
    return i < 56 ? &mon[i / 7][i % 7] : &mon_extra[i - 56];
}

/* ---- save ---- */

/* Write the game to hack.sav.  Returns 0 on success, nonzero if it could not be written.
 * The caller exits on success. */
int port_savegame(void)
{
    struct obj *o;
    size_t i;
    int n;
    struct bill *b;
    unsigned char *used_up;

    sfd = port_open(HACK_SAVEFILE, 'w');         /* first: savelev() gives up the level in memory */
    if (sfd < 0)
        return 1;
    save_failed = 0;
    /* Goods you used up are only on the bill, not in the inventory: note which they are while every object still exists (a stolen
     * one belongs to a monster, which savelev() frees). */
    for (n = 0, b = shop_bill; b != NULL; b = b->next)
        n++;
    used_up = alloc((unsigned)n + 1);
    for (n = 0, b = shop_bill; b != NULL; b = b->next)
        used_up[n++] = (b->obj->ofl & OF_UNPAID) == 0;
    clear_dirty_rect();
    savelev();                                   /* level.N; frees the level's lists */

    w32((int32_t)SAVE_MAGIC);
    w32(SAVE_VERSION);
    w32((int32_t)N_SAVE_SCALARS);
    for (i = 0; i < N_SAVE_SCALARS; i++)
        w32(scalar_get(i));
    for (i = 0; i < sizeof objknown; i++)
        w32(objknown[i]);
    wstr(plname);
    wstr(killer);
    for (i = 0; i < 18; i++) wstr(called_potion[i]);
    for (i = 0; i < 18; i++) wstr(called_scroll[i]);
    for (i = 0; i < 18; i++) wstr(called_wand[i]);
    for (i = 0; i < 18; i++) wstr(called_ring[i]);
    put_appearance(potion_app_p, potion_app_init);
    put_appearance(scroll_app_p, scroll_app_init);
    put_appearance(wand_app_p, wand_app_init);
    put_appearance(ring_app_p, ring_app_init);
    for (i = 0; i < MON_TEMPLATES; i++)          /* what changes in the monster tables: genocided letters, the tougher guard and shopkeeper */
        w32(template_at(i)->mlet);
    for (i = MON_TOUGHER; i < MON_TEMPLATES; i++) {
        w32(template_at(i)->mhd); w32(template_at(i)->mdefense);
    }

    n = 0;
    for (o = invent; o != NULL; o = o->nobj)
        n++;
    w32(n);
    for (o = invent; o != NULL; o = o->nobj) {
        w32(o->opos); w32((unsigned char)o->olet); w32(o->otyp); w32(o->ofl);
    }
    w32(obj_index(invent, uwep));
    w32(obj_index(invent, uarm));
    w32(obj_index(invent, uleft));
    w32(obj_index(invent, uright));
    w32(obj_index(invent, uarms));

    for (i = 0; i < NTIMER; i++) {
        const struct timer *t = &timers[i];
        size_t k;
        int fnid = -1, argkind = 0;
        intptr_t arg = t->arg;
        if (t->when == 0) {                      /* unused slot */
            w32(0);
            continue;
        }
        for (k = 0; k < ARRAY_LEN(timer_fns); k++)
            if (t->fn == timer_fns[k]) { fnid = (int)k; break; }
        if (fnid == 2) {                         /* lamp_tick: arg is a lit lamp in the inventory */
            arg = obj_index(invent, (const struct obj *)t->arg);
            argkind = 1;
        }
        if (fnid < 0 || (argkind == 1 && arg == 0)) {   /* cannot be restored: drop it */
            w32(0);
            continue;
        }
        w32((int32_t)t->when);
        w32(fnid);
        w32(argkind);
        w32((int32_t)arg);
        wstr(t->msg);
        w32(t->flagp ? scalar_index(t->flagp) : -1);
    }
    for (n = 0, b = shop_bill; b != NULL; b = b->next)
        n++;
    w32(n);
    for (n = 0, b = shop_bill; b != NULL; b = b->next, n++) {
        w32(used_up[n] ? BILL_USED_UP : obj_index(invent, b->obj));
        w32(b->price);
        if (used_up[n]) {                        /* the object itself: nothing else has it */
            w32((unsigned char)b->obj->olet); w32(b->obj->otyp); w32(b->obj->ofl);
        }
    }
    free(used_up);
    w32((int32_t)SAVE_MAGIC);                    /* trailer: detects truncation */
    port_close(sfd);
    if (save_failed) {                           /* a full disk: the game goes on, so take the level back */
        port_unlink(HACK_SAVEFILE);
        getlev();
        u_room = roomat(u_pos);
        pos2xy(u_pos);
        return 1;
    }
    return 0;
}

/* ---- restore ---- */

/* Say why hack.sav cannot be used and wait, because the start-of-game shop scrolls the message away. */
static int unusable_save(const char *why)
{
    port_close(sfd);
    port_puts("hack.sav ");
    port_puts(why);
    port_puts(".\r\nA new game starts; saving it will replace that file.  Type space to continue: ");
    wait_for_space();
    port_puts("\r\n");
    return 1;
}

/* Does the file end with the trailer?  Checked before anything is restored, so that a truncated file changes nothing.  Leaves the
 * file at its start. */
static int has_trailer(void)
{
    uint32_t last = 0;
    unsigned char c;

    while (port_read(sfd, &c, 1) == 1)
        last = last >> 8 | (uint32_t)c << 24;
    port_close(sfd);
    sfd = port_open(HACK_SAVEFILE, 'r');
    return last == SAVE_MAGIC;
}

/* If hack.sav exists, load it, read the level back and return 0 (the caller then just redraws).
 * Returns 1 for "start a new game" (no save file, or it was unusable). */
int lib_check_savefile(void)
{
    size_t i, nscalars;
    int n, k;
    struct obj *tail = NULL, *o;
    int ix[5], trailer;
    int32_t version;

    sfd = port_open(HACK_SAVEFILE, 'r');
    if (sfd < 0)
        return 1;
    trailer = has_trailer();
    if (sfd < 0)
        return 1;
    save_failed = 0;
    {
        uint32_t magic = (uint32_t)r32();
        size_t nsc;
        version = r32();
        nsc = (size_t)r32();
        if (magic != SAVE_MAGIC)
            return unusable_save("is not a save file of this program");
        if (version < SAVE_VERSION_MIN || version > SAVE_VERSION || nsc != N_SAVE_SCALARS)
            return unusable_save("was written by an incompatible version of Hack");
        if (!trailer)
            return unusable_save("is damaged (incomplete)");
    }
    port_puts("Restoring save file...\r\n");
    nscalars = N_SAVE_SCALARS;
    for (i = 0; i < nscalars; i++)
        scalar_set(i, r32());
    for (i = 0; i < sizeof objknown; i++)
        objknown[i] = (unsigned char)r32();
    plname = rstr();
    if (plname == NULL)
        plname = "J. Random Hacker";
    killer = rstr();
    for (i = 0; i < 18; i++) called_potion[i] = rstr();
    for (i = 0; i < 18; i++) called_scroll[i] = rstr();
    for (i = 0; i < 18; i++) called_wand[i] = rstr();
    for (i = 0; i < 18; i++) called_ring[i] = rstr();
    get_appearance(potion_app_p, potion_app_init);
    get_appearance(scroll_app_p, scroll_app_init);
    get_appearance(wand_app_p, wand_app_init);
    get_appearance(ring_app_p, ring_app_init);
    if (version >= 5) {
        for (i = 0; i < MON_TEMPLATES; i++)
            template_at(i)->mlet = (unsigned char)r32();
        for (i = MON_TOUGHER; i < MON_TEMPLATES; i++) {
            template_at(i)->mhd = (short)r32();
            template_at(i)->mdefense = (unsigned short)r32();
        }
    }

    invent = NULL;
    n = r32();
    for (k = 0; k < n && !save_failed; k++) {
        o = alloc(sizeof *o);
        o->opos = r32();
        o->olet = (char)r32();
        o->otyp = (unsigned char)r32();
        o->ofl = (unsigned short)r32();
        if (tail == NULL) invent = o; else tail->nobj = o;
        tail = o;
    }
    for (k = 0; k < 5; k++)
        ix[k] = r32();
    uwep = obj_at_index(invent, ix[0]);
    uarm = obj_at_index(invent, ix[1]);
    uleft = obj_at_index(invent, ix[2]);
    uright = obj_at_index(invent, ix[3]);
    uarms = obj_at_index(invent, ix[4]);

    memset(timers, 0, sizeof timers);
    for (i = 0; i < NTIMER; i++) {
        unsigned when = (unsigned)r32();
        int fnid, argkind, flag;
        intptr_t arg;
        if (when == 0)
            continue;
        fnid = r32(); argkind = r32(); arg = r32();
        timers[i].when = when;
        timers[i].fn = (fnid >= 0 && (size_t)fnid < ARRAY_LEN(timer_fns)) ? timer_fns[fnid] : NULL;
        if (argkind == 1) {
            const struct obj *lamp = obj_at_index(invent, (int)arg);
            timers[i].arg = (intptr_t)lamp;
        } else {
            timers[i].arg = arg;
        }
        timers[i].msg = rstr();
        if (timers[i].msg != NULL && timers[i].msg[0] == '\0')
            timers[i].msg = NULL;
        flag = r32();
        timers[i].flagp = (flag >= 0 && (size_t)flag < N_SAVE_SCALARS) ? save_scalars[flag].as_int : NULL;
    }
    shop_bill = NULL;
    n = r32();
    {
        struct bill *last = NULL;
        for (k = 0; k < n && !save_failed; k++) {
            struct bill *b = alloc(sizeof *b);
            int idx = r32();
            b->price = (unsigned short)r32();
            if (idx == BILL_USED_UP) {
                b->obj = alloc(sizeof *b->obj);
                b->obj->olet = (char)r32();
                b->obj->otyp = (unsigned char)r32();
                b->obj->ofl = (unsigned short)r32();
            } else {
                b->obj = obj_at_index(invent, idx);
            }
            if (b->obj == NULL) { free(b); continue; }
            if (last == NULL) shop_bill = b; else last->next = b;
            last = b;
        }
    }
    if ((uint32_t)r32() != SAVE_MAGIC || save_failed) {     /* damaged inside: half of it is loaded, so do not play on */
        port_close(sfd);
        port_puts("hack.sav is damaged.  Remove it to start a new game.\r\n");
        port_exit(1);
    }
    port_close(sfd);
    port_unlink(HACK_SAVEFILE);                  /* a save can be restored only once (GUESS: as the EXE) */

    /* things that do not survive a save: pointers into the old level */
    u_stuck = NULL;
    fight_target = NULL;
    u_swallowed = 0;
    getlev();
    u_room = roomat(u_pos);
    pos2xy(u_pos);
    u_oldx = cx;
    u_oldy = cy;
    vision_on();
    return 0;
}
