/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* attacktest.c -- does every monster that has an attack effect or a special function actually use it?  Each such monster is
 * put next to the hero on a generated level and made to take turns (dochug) until its effect has run, or 4000 turns have
 * passed.  The test build logs the special functions that run (HACK_FXLOG); the monster names in that log are the result.
 * Build and run: make attacktest (hack.lev.c's main is renamed). */
#include "config.h"           /* first: feature-test macros (setenv) under strict -std=c99 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hack.h"
#include "hack.lev.h"
#include "hack.mon.h"
#undef main            /* the Makefile renamed the game's main() to game_main for this build */

#define LOG "attacktest.log"

static int count_in_log(const char *kind, const char *name)
{
    FILE *f = fopen(LOG, "r");
    char line[256], want[160];
    int n = 0;
    if (f == NULL)
        return 0;
    snprintf(want, sizeof want, "%s %s ", kind, name);
    while (fgets(line, sizeof line, f))
        if (strncmp(line, want, strlen(want)) == 0)
            n++;
    fclose(f);
    return n;
}

static int has_effect(const struct permonst *pm)
{
    const struct attack *a = pm->attacks;
    for (;;) {
        if (a->effect != NULL)
            return 1;
        if (!(a->flags & (AT_MORE | AT_MORE_IF_HIT)))
            return 0;
        a++;
    }
}

int main(void)
{
    const struct permonst *all[MON_NTEMPL + 3];
    int n = 0, i, tested = 0, silent = 0;

    remove(LOG);
    setenv("HACK_FXLOG", LOG, 1);
    for (i = 0; i < MON_NTEMPL; i++)
        all[n++] = &(&mon[0][0])[i];
    for (i = 0; i < 3; i++)
        all[n++] = &mon_extra[i];

    for (i = 0; i < n; i++) {
        const struct permonst *pm = all[i];
        pos_t a = 0, b = 0, p;
        struct monst *m;
        int turn, seen_effect = 0;

        if (!has_effect(pm) || pm->mlet == 0)
            continue;
        rng_seed = (unsigned)(i * 7919 + 17);
        dlevel = 5;
        fmon = NULL; fobj = NULL; fgold = NULL; ftrap = NULL;
        nroom = 0; shopkeeper = NULL; shop_room = NULL; shop_door = 0; maze_level = 25;
        memset(levl, 0, sizeof levl); memset(rooms, 0, sizeof rooms);
        u_pos = 0; u_hp = u_hpmax = 1000;
        mklev();
        for (p = 0; p < NCELLS - ROWNO; p++)
            if (cell_typ(p) == CT_ROOM && cell_typ(p + DIR_E) == CT_ROOM) { a = p; b = p + DIR_E; break; }
        if (a == 0)
            continue;
        u_pos = a;
        u_swallowed = 0; u_blind = 0;
        m = makemon(pm);
        if (m == NULL)
            continue;
        tested++;
        for (turn = 0; turn < 4000 && !seen_effect; turn++) {
            u_hp = u_hpmax = 1000;
            u_pos = a;
            m->mpos = b;
            m->mhp = m->orig_hp = 1000;
            m->mmode = 0;
            m->mattr = 0;
            moves++;
            mtmp = m;
            dochug();
            if (fmon != m) {                       /* the monster was removed (it can split, teleport away ...) */
                struct monst *q;
                for (q = fmon; q != NULL && q != m; q = q->nmon)
                    ;
                if (q == NULL)
                    break;
            }
            seen_effect = count_in_log("E", pm->mname) > 0;
        }
        fprintf(stderr, "\n%-14s %s\n", pm->mname, seen_effect ? "effect ran" : "NO EFFECT in 4000 turns");   /* stderr: the game draws on stdout */
        if (!seen_effect)
            silent++;
    }
    fprintf(stderr, "%d monsters with attack effects tested, %d never used one\n", tested, silent);
    return silent != 0;
}
