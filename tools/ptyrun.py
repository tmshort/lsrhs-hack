#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Run the reconstruction in a pty with scripted keys; print the final 80x25 screen
in the same format as dosrun.py.   usage: ptyrun.py --bin ./hack_test --dir DIR --keys '...'"""
import argparse, os, pty, select, sys, time, struct, fcntl, termios
import pyte
sys.path.insert(0, os.path.dirname(__file__))
from dosrun import parse_keys, COLS, ROWS

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', required=True); ap.add_argument('--dir', required=True)
    ap.add_argument('--keys', default=''); ap.add_argument('--time', default='12:00:00.00')
    ap.add_argument('--env', action='append', default=[])
    ap.add_argument('--quiet', type=float, default=0.6)
    ap.add_argument('--snap'); ap.add_argument('--attrs', help='write JSON list of the colour of every cell (25x80 hex digits) per key request'); ap.add_argument('--delay', type=float, default=0.12)
    a = ap.parse_args()
    os.makedirs(a.dir, exist_ok=True)
    env = dict(os.environ, HACKDIR=os.path.abspath(a.dir), HACK_DOSTIME=a.time,
               HACK_CHARSET='utf8', TERM='xterm', LANG='en_US.UTF-8')
    for e in a.env:
        k, v = e.split('=', 1); env[k] = v
    binpath = os.path.abspath(a.bin)
    screen = pyte.Screen(COLS, ROWS); stream = pyte.ByteStream(screen)
    pid, fd = pty.fork()
    if pid == 0:
        os.chdir(a.dir); os.execve(binpath, [binpath], env)
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', ROWS, COLS, 0, 0))
    def drain(t):
        end = time.time() + t; got = False
        while time.time() < end:
            r, _, _ = select.select([fd], [], [], 0.05)
            if r:
                try: d = os.read(fd, 65536)
                except OSError: return got, True
                if not d: return got, True
                stream.feed(d); got = True; end = time.time() + t
        return got, False
    def text():
        return '\n'.join(r.rstrip() for r in screen.display) + '\ncursor=(%d,%d)' % (screen.cursor.x, screen.cursor.y)
    PYTE_COLORS = {'default': 7, 'white': 7, 'black': 0, 'blue': 1, 'green': 2, 'cyan': 3, 'red': 4, 'magenta': 5, 'brown': 6,
                   'brightblack': 8, 'brightblue': 9, 'brightgreen': 10, 'brightcyan': 11, 'brightred': 12, 'brightmagenta': 13,
                   'brightbrown': 14, 'brightyellow': 14, 'brightwhite': 15,
                   'af5f00': 6}        # 256-colour 130, how the port draws CGA brown
    def attr_text():
        """One hex digit per cell, 25 rows of 80: the foreground colour (0-f); blank cells count as 7 (as dosrun.py's --attrs)."""
        out = []
        for y in range(ROWS):
            for x in range(COLS):
                c = screen.buffer[y][x]
                out.append('%x' % (7 if c.data == ' ' else PYTE_COLORS.get(c.fg, 7)))
        return ''.join(out)
    snaps = []; attrs = []
    drain(1.5)
    keys = bytes(parse_keys(a.keys)); dead = False
    for k in keys:
        snaps.append(text()); attrs.append(attr_text())
        try: os.write(fd, bytes([k]))
        except OSError: dead = True; break
        _, dead = drain(a.delay)
        if dead: break
    if not dead: _, dead = drain(a.quiet)
    if a.snap:
        import json; snaps.append(text()); json.dump(snaps, open(a.snap, 'w'))
    if a.attrs:
        import json; attrs.append(attr_text()); json.dump(attrs, open(a.attrs, 'w'))
    sys.stdout.write('+' + '-' * COLS + '+  final; exited=%s\n' % dead)
    for row in screen.display:
        sys.stdout.write('|' + row.ljust(COLS)[:COLS] + '|\n')
    sys.stdout.write('+' + '-' * COLS + '+  cursor=(%d,%d)\n' % (screen.cursor.x, screen.cursor.y))
    try: os.kill(pid, 9)
    except OSError: pass

if __name__ == '__main__': main()
