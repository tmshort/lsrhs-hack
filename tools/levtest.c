/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* levtest.c -- stress the level generator: build levels 1..30 with many random seeds, with the
 * monster/object/trap lists emptied between runs.  Build: make levtest (uses hack.lev.c with main renamed). */
#include "hack.h"
#include "hack.lev.h"
#include "port.h"
#include <stdio.h>
#undef main            /* the Makefile renamed the game's main() to game_main for this build */

int main(void)
{
    int lev, seed, shops = 0, mazes = 0, total = 0;
    for (lev = 1; lev <= 30; lev++) {
        for (seed = 1; seed <= 150; seed++) {
            rng_seed = (unsigned)(seed * 7919 + lev * 104729) & 0xffff;
            dlevel = lev;
            fmon = NULL; fobj = NULL; fgold = NULL; ftrap = NULL;
            nroom = 0; shopkeeper = NULL; shop_room = NULL; shop_door = 0; maze_level = 25;
            memset(levl, 0, sizeof levl); memset(rooms, 0, sizeof rooms);
            u_pos = 0; u_hp = 12; u_hpmax = 12;
            mklev();
            total++;
            if (shop_room != NULL) shops++;
            if (nroom == 0) mazes++;
        }
    }
    printf("levtest: %d levels generated, %d with a shop, %d without rooms (mazes)\n", total, shops, mazes);
    return 0;
}
