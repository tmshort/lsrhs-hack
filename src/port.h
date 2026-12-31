/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* port.h -- platform layer replacing DOS/Lattice services used by HACK.EXE.
 * Implemented in port.c (POSIX: macOS/Linux/BSD).  Game code must use ONLY these
 * calls for screen, keyboard, files, shell and time; never <curses.h> or DOS calls.
 *
 * Mapping of EXE primitives (analysis/funcs.tsv, modules lib/scr):
 *   int10h AH=02 set cursor   -> port_gotoxy        (scr_gotoxy  0xef22)
 *   int10h AH=0E/09 putch     -> port_putch         (scr_putch   0xf015, 0xf00d)
 *   int10h scroll/clear       -> port_cls/clreol/scroll
 *   int21h AH=07/08 getch     -> port_getkey        (lib_getch   0xf6bb)
 *   int21h AH=3D/3C/3E/3F/40  -> port_open/creat/close/read/write (0xf3fe,0xf422,0xf438,0xf449)
 *   int21h AH=2Ch get time    -> seeds rng in randomize()         (0xf609)
 *   getenv (DOS env block)    -> port_getenv                       (0xf6e3)
 *   \COMMAND.COM spawn        -> port_shell                        (0xf670)
 */
#ifndef PORT_H
#define PORT_H
#include <stddef.h>
#include "attrs.h"

#define SCR_COLS 80
#define SCR_ROWS 25      /* EXE uses 80x25 text mode; row 0 = message line, status at bottom */

/* ---- file names used by the DOS build (keep identical behaviour, forward slashes) ---- */
#define HACK_SCOREFILE "hack.lst"     /* DS:0e1f was "\\hack.lst" */
#define HACK_SAVEFILE  "hack.sav"     /* DS:4e00 */
#define HACK_LEVELFMT  "level.%d"     /* DS:48dc 'level.' + number */
#define HACK_HELPFILE  "moves"        /* DS:096e 'moves' (help text; see MOVES in the distribution) */
#define HACK_ENVVAR    "HACK"         /* DS:174c */

/* converts DOS-style names: backslashes -> '/', strips a leading '/' (the \hack.lst case);
 * result valid until next call.  Environment variable HACKDIR, if set, is prepended. */

/* ---- lifecycle ---- */
void port_init(void);              /* raw tty, cursor addressing, 80x25 assumed */
NORETURN void port_exit(int status);        /* restore tty and exit */

/* ---- screen (0-based col,row) ---- */
void port_gotoxy(int x, int y);
void port_putch(int c);            /* handles \b \r \n \t \a, wraps at column 80 */
void port_putglyph(int c);         /* a map glyph in its colour (EXE efa7); put_map_char and the corner list's repaint use it */
void port_puts(const char *s);
void port_cls(void);
void port_clreol(void);

/* ---- keyboard ----
 * Returns an ASCII code 0..127 for ordinary keys.  Extended keys (arrows, keypad) are
 * returned as 0x100 | DOS scan code (up=0x48 left=0x4b right=0x4d down=0x50 home=0x47
 * pgup=0x49 end=0x4f pgdn=0x51 ins=0x52 del=0x53) so the key-binding tables from the EXE
 * (cmdtab[].key 0xc8.. == 0x80|scan) can be matched with (code & 0xff) | 0x80. */
int  port_getkey(void);
/* keys the game tests for (port_getkey returns the byte the terminal sent) */
#define KEY_CTRL_A 0x01   /* the EXE's cheat key at the genocide prompt */
#define KEY_BS     0x08   /* backspace */
#define KEY_ESC    0x1b   /* escape: cancels a prompt */
#define KEY_DEL    0x7f   /* delete, also erases a character */
/* what port_getkey returns for a key that sends the DOS scan code (0x100 + scan code) */
#define SCAN_HOME  0x147
#define SCAN_UP    0x148
#define SCAN_PGUP  0x149
#define SCAN_LEFT  0x14b
#define SCAN_RIGHT 0x14d
#define SCAN_END   0x14f
#define SCAN_DOWN  0x150
#define SCAN_PGDN  0x151
#define SCAN_INS   0x152
#define SCAN_DEL   0x153

/* ---- files: DOS-handle-style API (EXE read/write by handle) ---- */
int  port_open(const char *name, int mode);   /* mode 'r','w','a'; returns fd or -1 */
int  port_open_data(const char *name);     /* read-only data file: as port_open 'r', else in the data directory */
int  port_close(int fd);
int  port_read(int fd, void *buf, unsigned n);
int  port_text_to_cp437(unsigned char *buf, int n); /* UTF-8 text -> CP437 bytes in place (new length); other input unchanged */
int  port_write(int fd, const void *buf, unsigned n);
int  port_unlink(const char *name);

/* ---- misc ---- */
const char *port_getenv(const char *name);
int  port_shell(void);             /* run $SHELL; EXE ran \COMMAND.COM */

#endif
