/* hack.save.h -- declarations from hack.save.c: the portable save/restore code. */
#ifndef HACK_SAVE_H
#define HACK_SAVE_H

#include "hack.h"

int port_savegame(void);        /* EXE f5a4: write hack.sav (the whole game state); 0 = success */
int lib_check_savefile(void);   /* EXE f5d1: restore an old hack.sav if there is one; 0 = restored, nonzero = start a new game */

#endif
