/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* port.c -- POSIX implementation of port.h.  ANSI escape sequences, no curses dependency. */
#include "config.h"   /* first: feature-test macros */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <signal.h>
#include <time.h>
#include <sys/time.h>
#include <dirent.h>
#include <strings.h>
#include "hack.h"
#include "port.h"
#include "cp437.h"
#ifdef HACK_TESTHOOKS
#include "state_vars.h"
#endif

static void port_beep(void);   /* used by port_putch below its definition */

/* ------------------------------------------------------------------ rng
 * Bit-exact port of EXE f616 (rn2): 9 rounds of x = 2x + (parity_even(hi(x) & 0xb4)),
 * state kept in 16 bits (DS:4fa8); result = state % n (unsigned). */
#ifdef HACK_TESTHOOKS
#include <execinfo.h>
static FILE *rnglog; static long rngcount = -1, rngbt = -2;
static void rng_init(void)
{
    if (rngcount == -1) {
        const char *f = getenv("HACK_RNGLOG"), *b = getenv("HACK_RNGBT");
        rngcount = 0; rngbt = b ? atol(b) : -2;
        if (f) { rnglog = fopen(f, "w"); if (rnglog) setvbuf(rnglog, NULL, _IOLBF, 0); }
    }
}
static void rng_trace(int n, unsigned x)
{
    rng_init();
    if (rnglog) fprintf(rnglog, "%d %u\n", n, x);
    if (rngcount == rngbt) { void *bt[24]; int k = backtrace(bt, 24); if (rnglog) { fflush(rnglog); backtrace_symbols_fd(bt, k, fileno(rnglog)); } }
    rngcount++;
}
#endif
int rn2(int n)
{
    unsigned x = rng_seed & 0xffff;

    for (int i = 0; i < 9; i++) {
        unsigned hi = (x >> 8) & 0xb4;
        int par = __builtin_parity(hi);          /* 1 when odd */
        x = ((x << 1) & 0xffff) | (par ? 0 : 1); /* jpo skips stc => carry set iff parity EVEN */
    }
#ifdef HACK_TESTHOOKS
    rng_trace(n, x);       /* logs n and the state after the step, like the EXE hook at f631 */
#endif
    rng_seed = x;
    /* n == 0: the EXE executes `div cx` with cx = 0 and dies with a DOS divide error.  This happens in the original
     * (e.g. the falling-boulder trap with armor class 0..3, rn2(u_ac >> 2)).  We deliberately return 0 instead of
     * crashing; the generator state has already advanced, exactly as in the EXE up to the faulting instruction. */
    {
        unsigned d16 = (unsigned)n & 0xffff;       /* the EXE divides by cx as an unsigned 16-bit word */
        return d16 != 0 ? (int)(x % d16) : 0;       /* negative n therefore divides by 65536 + n */
    }
}
int rnd(int n)       { return rn2(n) + 1; }
int rn1(int x, int y){ return rn2(x) + y; }
int d(int n, int x)
{
    rng_acc = n;
    while (--n >= 0) rng_acc += rn2(x);
    return rng_acc;
}
static void port_seed_time(unsigned *seed)
{
    struct timeval tv; struct tm tm;
    gettimeofday(&tv, 0); localtime_r(&tv.tv_sec, &tm);
#ifdef HACK_TESTHOOKS
    /* test only: HACK_DOSTIME=H:M:S.C fixes the "DOS clock" so runs can be compared with HACK.EXE */
    { const char *t = getenv("HACK_DOSTIME"); int H, M, S, C;
      if (t && sscanf(t, "%d:%d:%d.%d", &H, &M, &S, &C) == 4) {
          tm.tm_hour = H; tm.tm_min = M; tm.tm_sec = S; tv.tv_usec = C * 10000; } }
#endif
    unsigned dx = (unsigned)(tm.tm_sec << 8) | (unsigned)(tv.tv_usec / 10000);  /* DH=sec DL=1/100s */
    unsigned cxreg = (unsigned)(tm.tm_hour << 8) | (unsigned)tm.tm_min;           /* CH=hour CL=min  */
    *seed = (*seed + dx + cxreg) & 0xffff;
}
void randomize(void) { port_seed_time(&rng_seed); }

/* EXE f58c: idx = (pos - 0x379e) >> 1; cx = idx / 23; cy = idx % 23.  Here pos is already idx. */
void pos2xy(pos_t p) { cx = p / ROWNO; cy = p % ROWNO; }

/* Apple clang's -Wallocator-wrappers goes by the name (anything called "alloc") and ignores the attribute. */
#ifdef __has_warning
#if __has_warning("-Wallocator-wrappers")
#pragma clang diagnostic ignored "-Wallocator-wrappers"
#endif
#endif
MALLOC_LIKE void *alloc(unsigned n)
{
    void *p = malloc(n);
    if (!p) { fprintf(stderr, "%u too big\n", n); port_exit(1); }   /* EXE f4cae: "%d too big\n" */
    memset(p, 0, n);   /* not in EXE; harmless, EXE heap from DOS usually zero */
    return p;
}

/* ------------------------------------------------------------------ paths */
static const char *port_path(const char *dosname)
{
    static char buf[512];
    const char *dir = getenv("HACKDIR");
    size_t n = 0;
    if (dir && *dir) { n = strlen(dir); if (n > 400) n = 400; memcpy(buf, dir, n); if (buf[n-1] != '/') buf[n++] = '/'; }
    const char *s = dosname;
    while (*s == '\\' || *s == '/') s++;
    for (; *s && n < sizeof buf - 1; s++) buf[n++] = (*s == '\\') ? '/' : *s;
    buf[n] = 0;
    return buf;
}

/* ------------------------------------------------------------------ tty */
static struct termios saved_tio;
static int tty_raw, cur_x, cur_y;
/* how CP437 glyph bytes (walls 0xda.., floor 0xb0, the hero 0x01, ...) are shown:
 * 0 = raw bytes (a DOS-style terminal), 1 = UTF-8 box/shade characters, 2 = plain ASCII.
 * Chosen from $HACK_CHARSET (cp437|utf8|ascii) or, by default, from the locale. */
static int charset = 2;
static void pick_charset(void)
{
    const char *e = getenv("HACK_CHARSET");
    if (e && *e) {
        charset = !strcmp(e, "cp437") ? 0 : !strcmp(e, "utf8") ? 1 : 2;
        return;
    }
    e = getenv("LC_ALL");
    if (!e || !*e) e = getenv("LC_CTYPE");
    if (!e || !*e) e = getenv("LANG");
    charset = (e && (strstr(e, "UTF-8") || strstr(e, "utf8") || strstr(e, "UTF8") || strstr(e, "utf-8"))) ? 1 : 2;
}
static void put_glyph_byte(int c)
{
    c &= 0xff;
    if (c >= 0x20 && c < 0x7f) putchar(c);
    else if (charset == 0) putchar(c);
    else if (charset == 1) fputs(cp437_utf8[c], stdout);
    else putchar(cp437_ascii[c]);
}

/* Colour.  HACK.EXE draws every map glyph with the BIOS "write character and attribute" call and an attribute it works out from the
 * character (EXE efa7); text is always attribute 7 (light grey, the terminal's own colour here).  In the EXE:
 *   a glyph below 0x07 (the hero, 0x01), a door (0xce) or a character below 0xb3 (ASCII, the floor 0xb0, the corridor 0xb1): (ch & 15) ^ 7,
 *   with 0 (ch & 15 == 7) shown as 10 and 8 (ch & 15 == 15) as 9;  any other box-drawing character (the walls): 2, green.
 * The EXE also skips colour on a monochrome display; here colour is used when stdout is a terminal, unless $NO_COLOR is set or
 * $HACK_COLOR is 0 (1 forces it on).  The CGA colour numbers become ANSI colours below. */
static int color_on = -1;
static int glyph_attr(int ch)
{
    int a;

    ch &= 0xff;
    if (ch >= 0x07 && ch < 0x20)
        return 7;                                   /* control codes are written as characters, with no attribute */
    if (ch >= 0xb3 && ch != 0xce)
        return 2;
    a = (ch & 15) ^ 7;
    if (a == 0)
        a = 10;
    else if (a == 8)
        a = 9;
    return a;
}
void port_putglyph(int c)
{
    static const char ansi[8] = { 0, 4, 2, 6, 1, 5, 3, 7 };     /* CGA colour 0..7 (black, blue, green, cyan, red, magenta, brown, grey) */
    int a = 7;

    if (color_on < 0) {
        const char *e = getenv("HACK_COLOR");
        const char *t = getenv("TERM"), *nc = getenv("NO_COLOR");
        if (e && *e)
            color_on = strcmp(e, "0") != 0;
        else
            color_on = isatty(1) && !(nc && *nc) && !(t && !strcmp(t, "dumb"));
    }
    if (color_on)
        a = glyph_attr(c);
    if (a == 7) {
        port_putch(c);
        return;
    }
    if (a == 6)                                     /* CGA brown is orange-brown (170,85,0); ANSI's "yellow" 33 is a dim yellow or olive */
        fputs("\033[38;5;130m", stdout);
    else
        printf("\033[%dm", ((a & 8) ? 90 : 30) + ansi[a & 7]);
    port_putch(c);
    fputs("\033[0m", stdout);
}
/* The DOS cursor is a blinking underscore (BIOS cursor shape 0x0607); a terminal's block cursor would cover the hero.  Set it with
 * DECSCUSR (xterm, iTerm2, GNOME Terminal, kitty, Windows Terminal ...; others ignore it) and put the terminal's own shape back on
 * exit.  $HACK_CURSOR=0 leaves the cursor alone. */
static int cursor_set;
static void set_cursor_shape(void)
{
    const char *e = getenv("HACK_CURSOR"), *t = getenv("TERM");

    if (cursor_set || !isatty(1) || (e && !strcmp(e, "0")) || (t && !strcmp(t, "dumb")))
        return;
    fputs("\033[3 q", stdout);
    fflush(stdout);
    cursor_set = 1;
}
static void restore_tty(void)
{
    if (cursor_set) { fputs("\033[0 q", stdout); fflush(stdout); cursor_set = 0; }
    if (tty_raw) { tcsetattr(0, TCSAFLUSH, &saved_tio); tty_raw = 0; }
}
static void on_sig(int s) { restore_tty(); fputs("\033[0m\r\n", stdout); fflush(stdout); signal(s, SIG_DFL); raise(s); }

void port_init(void)
{
    pick_charset();
    if (isatty(0) && tcgetattr(0, &saved_tio) == 0) {
        struct termios t = saved_tio;
        t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG | IEXTEN);
        t.c_iflag &= ~(tcflag_t)(ICRNL | IXON);
        t.c_cc[VMIN] = 1; t.c_cc[VTIME] = 0;
        tcsetattr(0, TCSAFLUSH, &t);
        tty_raw = 1;
    }
    signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);
    set_cursor_shape();
    port_cls();
}
void port_exit(int status)
{
    port_gotoxy(0, SCR_ROWS - 1);
    fputs("\033[0m\r\n", stdout); fflush(stdout);
    restore_tty();
    exit(status);
}

/* ------------------------------------------------------------------ screen */
void port_gotoxy(int x, int y)
{
    if (x < 0) x = 0;
    if (x >= SCR_COLS) x = SCR_COLS - 1;
    if (y < 0) y = 0;
    if (y >= SCR_ROWS) y = SCR_ROWS - 1;
    cur_x = x; cur_y = y;
    printf("\033[%d;%dH", y + 1, x + 1);
}
void port_putch(int c)
{
    switch (c) {
    case '\a': port_beep(); return;
    case '\b': if (cur_x > 0) { cur_x--; fputs("\b", stdout); } return;
    case '\r': cur_x = 0; putchar('\r'); return;
    case '\n': if (cur_y < SCR_ROWS - 1) cur_y++; putchar('\n'); putchar('\r'); cur_x = 0; return;
    case '\t': do port_putch(' '); while (cur_x & 7); return;
    default: break;
    }
    put_glyph_byte(c);
    if (++cur_x >= SCR_COLS) { cur_x = 0; if (cur_y < SCR_ROWS - 1) cur_y++; fputs("\r\n", stdout); }
}
void port_puts(const char *s) { while (*s) port_putch((unsigned char)*s++); }

/* The byte of p[0..] (a UTF-8 sequence) in CP437, with its length in *len; -1 if it is not valid UTF-8 or not a
 * character the game uses.  ASCII maps to itself; of the rest only the high half of CP437 and the smiley (byte 0x01,
 * the player glyph) are mapped, so the other control codes keep their meaning as control codes. */
static int utf8_to_cp437(const unsigned char *p, int avail, int *len)
{
    int c, l;
    if (p[0] < 0x80) { *len = 1; return p[0]; }
    l = (p[0] >= 0xc2 && p[0] <= 0xdf) ? 2 : (p[0] >= 0xe0 && p[0] <= 0xef) ? 3 : 0;
    if (l == 0 || l > avail) return -1;
    for (c = 1; c < 256; c = (c == 1) ? 0x80 : c + 1)
        if ((int)strlen(cp437_utf8[c]) == l && memcmp(cp437_utf8[c], p, (size_t)l) == 0) { *len = l; return c; }
    return -1;
}

int port_text_to_cp437(unsigned char *buf, int n)
{
    int i, o, len;
    for (i = 0; i < n; i += len)                  /* first check that every character converts */
        if (utf8_to_cp437(buf + i, n - i, &len) < 0)
            return n;                             /* not UTF-8 (e.g. the original CP437 file): leave it */
    for (i = o = 0; i < n; i += len)
        buf[o++] = (unsigned char)utf8_to_cp437(buf + i, n - i, &len);
    return o;
}
void port_cls(void) { fputs("\033[2J\033[H", stdout); cur_x = cur_y = 0; }
void port_clreol(void) { fputs("\033[K", stdout); }
static void port_flush(void) { fflush(stdout); }
static void port_beep(void) { putchar('\a'); }

/* ------------------------------------------------------------------ keyboard */
/* Bytes that were read while looking for an escape sequence but turned out to be ordinary keys: returned first by rawc(). */
static int pushed[4], npushed;
static int rawc(void)
{
    unsigned char c;
    if (npushed > 0)
        return pushed[--npushed];
    port_flush();
    return read(0, &c, 1) == 1 ? c : -1;
}
static void unget_keys(int first, int second)       /* give back `first` and then `second` (if not -1) */
{
    if (second >= 0) pushed[npushed++] = second;
    if (first >= 0) pushed[npushed++] = first;
}
static int port_keypending(void)
{
    fd_set fds; struct timeval tv = {0, 0};
    FD_ZERO(&fds); FD_SET(0, &fds);
    return select(1, &fds, 0, 0, &tv) > 0;
}
#ifdef HACK_TESTHOOKS
static unsigned long crc32_step(unsigned long crc, unsigned char byte)    /* the usual CRC-32, one byte */
{
    int i;
    crc ^= byte;
    for (i = 0; i < 8; i++)
        crc = (crc >> 1) ^ (0xedb88320UL & (0UL - (crc & 1)));
    return crc;
}
static void mon_dump(void)
{
    { static long kn2; const char *dv = getenv("HACK_DIVE");
      if (dv && kn2 > 20 && kn2 % atol(dv) == 0 && xdnstair) u_pos = xdnstair;
      kn2++; }
    { const char *g = getenv("HACK_GODHP"); if (g) { u_hp = u_hpmax = atoi(g); } }
    rng_init();
    if (rnglog) { static int kn; fprintf(rnglog, "KEY %d\n", kn++); }
    static FILE *f; static int init;
    struct monst *m;
    if (!init) { const char *n = getenv("HACK_MONLOG"); init = 1; if (n) f = fopen(n, "w"); }
    {   /* HACK_STATELOG=file: the scalar globals whose EXE address is known, one line per key request (see tools/statecmp.py) */
        static FILE *sf; static int sinit;
        if (!sinit) { const char *n = getenv("HACK_STATELOG"); sinit = 1; if (n) sf = fopen(n, "w"); }
        if (sf) {
#define STATE_X(n, off) fprintf(sf, "%s=%u ", #n, (unsigned)(unsigned short)(n));
            STATE_VARS(STATE_X)
#undef STATE_X
            {   /* the map and the monster list, as checksums (tools/statecmp.py); HACK_LEVLLOG has the map itself */
                unsigned long crc = 0xffffffffUL;
                char mtext[64];
                const struct monst *mm;
                int k, b;
                static FILE *lf; static int linit;
                for (k = 0; k < NCELLS; k++) {
                    unsigned char cell[2] = { levl[k].scrsym, levl[k].fl };
                    for (b = 0; b < 2; b++) crc = crc32_step(crc, cell[b]);
                }
                fprintf(sf, "levl=%08lx ", ~crc & 0xffffffffUL);
                crc = 0xffffffffUL;
                for (mm = fmon; mm; mm = mm->nmon) {
                    int n = snprintf(mtext, sizeof mtext, "%d,%c,%02x,%02x,%d;", mm->mpos, mm->mdat.mlet ? mm->mdat.mlet : '?', mm->mattr, mm->mmode, mm->mhp);
                    for (b = 0; b < n; b++) crc = crc32_step(crc, (unsigned char)mtext[b]);
                }
                fprintf(sf, "mons=%08lx ", ~crc & 0xffffffffUL);
                crc = 0xffffffffUL;
                {
                    const struct obj *oo;
                    static FILE *of; static int oinit;
                    if (!oinit) { const char *n = getenv("HACK_OBJLOG"); oinit = 1; if (n) of = fopen(n, "w"); }
                    for (oo = fobj; oo; oo = oo->nobj) {
                        int n = snprintf(mtext, sizeof mtext, "%d,%02x,%d,%04x;", oo->opos, (unsigned char)oo->olet, oo->otyp, oo->ofl);
                        for (b = 0; b < n; b++) crc = crc32_step(crc, (unsigned char)mtext[b]);
                        if (of) fputs(mtext, of);
                    }
                    if (of) { fputc('\n', of); fflush(of); }
                }
                fprintf(sf, "objs=%08lx ", ~crc & 0xffffffffUL);
                if (!linit) { const char *n = getenv("HACK_LEVLLOG"); linit = 1; if (n) lf = fopen(n, "w"); }
                if (lf) {
                    for (k = 0; k < NCELLS; k++) fprintf(lf, "%02x%02x", levl[k].scrsym, levl[k].fl);
                    fprintf(lf, "\n"); fflush(lf);
                }
            }
            fprintf(sf, "\n"); fflush(sf);
        }
    }
    if (!f) return;
    fprintf(f, "R%d,%d,%d,%d|", u_regeneration, u_searching, u_see_invisible, u_stealth);
    for (m = fmon; m; m = m->nmon)
        fprintf(f, "%d,%d,%c,%02x,%02x,%d;", m->mpos / ROWNO, m->mpos % ROWNO, m->mdat.mlet ? m->mdat.mlet : '?', m->mattr, m->mmode, m->mhp);
    fprintf(f, "\n"); fflush(f);
}
#endif
int port_getkey(void)
{
#ifdef HACK_TESTHOOKS
    mon_dump();
#endif
    int c = rawc();
    if (c < 0) port_exit(0);
    if (c != KEY_ESC) return c & 0x7f;
    if (!port_keypending()) return KEY_ESC;
    int c2 = rawc();
    if (c2 != '[' && c2 != 'O') { unget_keys(c2, -1); return KEY_ESC; }   /* ESC, then an ordinary key */
    int c3 = rawc();
    switch (c3) {
    case 'A': return SCAN_UP; case 'B': return SCAN_DOWN; case 'C': return SCAN_RIGHT; case 'D': return SCAN_LEFT;
    case 'H': return SCAN_HOME; case 'F': return SCAN_END;
    case '1': case '2': case '3': case '4': case '5': case '6': {
        int c4 = rawc();                      /* ESC [ n ~ */
        if (c4 != '~') { if (c4 >= 0) pushed[npushed++] = c4; unget_keys(c2, c3); return KEY_ESC; }   /* deliver ESC [ n c4 as typed */
        static const int m[] = {0, SCAN_HOME, SCAN_INS, SCAN_DEL, SCAN_END, SCAN_PGUP, SCAN_PGDN};
        return m[c3 - '0'];
    }
    default: unget_keys(c2, c3); return KEY_ESC;       /* not a key we know: deliver the bytes as typed */
    }
}

/* ------------------------------------------------------------------ files */
/* DOS file names are case-insensitive: if `path` does not exist, look for a file in the same
 * directory whose name matches ignoring case (MOVES vs moves).  Result valid until next call. */
static const char *find_ci(const char *path)
{
    static char buf[1024 + 1 + 256];            /* a directory of up to 1023 characters, a slash and a name of up to 255 */
    char dir[1024];
    const char *slash = strrchr(path, '/'), *base = slash ? slash + 1 : path;
    size_t dl = slash ? (size_t)(slash - path) : 0;
    DIR *dp;
    struct dirent *de;

    if (access(path, F_OK) == 0)
        return path;
    if (dl >= sizeof dir - 1) return path;
    memcpy(dir, path, dl); dir[dl] = 0;
    dp = opendir(dl ? dir : ".");
    if (!dp) return path;
    while ((de = readdir(dp)) != NULL) {
        if (strcasecmp(de->d_name, base) == 0) {
            snprintf(buf, sizeof buf, "%s%s%s", dl ? dir : "", dl ? "/" : "", de->d_name);
            closedir(dp);
            return buf;
        }
    }
    closedir(dp);
    return path;
}

int port_open(const char *name, int mode)
{
    const char *p = port_path(name);
    switch (mode) {
    case 'r': return open(find_ci(p), O_RDONLY);
    case 'w': return open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    case 'a': return open(p, O_WRONLY | O_CREAT | O_APPEND, 0644);
    default:
        break;
    }
    return -1;
}

/* A read-only data file: the same place as the game's other files ($HACKDIR, else the current directory) first, as
 * in the DOS original; failing that, HACK_DATADIR, so that ./hack run from anywhere finds the help text. */
int port_open_data(const char *name)
{
    int fd = port_open(name, 'r');
    if (fd < 0) {
        char path[512];
        snprintf(path, sizeof path, "%s/%s", HACK_DATADIR, name);
        fd = open(find_ci(path), O_RDONLY);
    }
    return fd;
}
int port_close(int fd) { return close(fd); }
int port_read(int fd, void *buf, unsigned n) { return (int)read(fd, buf, n); }
int port_write(int fd, const void *buf, unsigned n) { return (int)write(fd, buf, n); }
int port_unlink(const char *name) { return unlink(find_ci(port_path(name))); }

const char *port_getenv(const char *name) { return getenv(name); }
int port_shell(void)
{
    const char *sh = getenv("SHELL");
    restore_tty();
    fputs("\033[0m\r\n", stdout); fflush(stdout);
    int r = system(sh && *sh ? sh : "/bin/sh");
    if (isatty(0)) { struct termios t = saved_tio; t.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ISIG | IEXTEN); t.c_iflag &= ~(tcflag_t)(ICRNL | IXON); t.c_cc[VMIN] = 1; t.c_cc[VTIME] = 0; tcsetattr(0, TCSAFLUSH, &t); tty_raw = 1; }
    set_cursor_shape();
    return r;
}
