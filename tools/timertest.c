/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* timertest.c -- unit test of the timer table: cancel_slow_poison() must cancel the slow-poison timers (callback
 * timer_losestr) and leave the others alone.  Build and run: make timertest (hack.lev.c's main is renamed). */
#include <stdio.h>
#include "hack.h"
#include "hack.cmd.h"
#include "hack.lev.h"
#include "hack.misc.h"
#undef main            /* the Makefile renamed the game's main() to game_main for this build */

int main(void)
{
    int i, before = 0, after = 0;

    start_timer(600, timer_losestr, -1, NULL, NULL);               /* as the poison code arms them (hack.misc.c) */
    start_timer(300, timer_losestr, 1, "You feel weaker.", NULL);
    start_timer(50, lamp_tick, 0, NULL, NULL);                      /* an unrelated timer: must survive */
    for (i = 0; i < NTIMER; i++)
        before += timers[i].when != 0;
    cancel_slow_poison();
    for (i = 0; i < NTIMER; i++)
        after += timers[i].when != 0;
    printf("timers armed: %d before, %d after cancel_slow_poison (expected %d)\n", before, after, before - 2);
    return after == before - 2 ? 0 : 1;
}
