#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Headless runner for HACK.EXE: a tiny DOS/BIOS environment on top of Unicorn.

Runs the original 16-bit EXE deterministically with scripted keystrokes and a fixed
DOS clock, so its screen can be compared with the reconstruction.

usage: dosrun.py --exe HACK.EXE --dir SANDBOX [--keys "..."] [--time H:M:S.C]
                 [--env 'HACK=name Todd'] [--dump-each] [--max-insns N]
Key string escapes: \\n = Enter (0x0d), \\e = ESC, \\xNN, ^X = control-X.
Only int 21h and int 10h are implemented; anything else is reported and ignored.
"""
import argparse, json, os, struct, sys, zlib
from unicorn import *
from unicorn.x86_const import *

COLS, ROWS = 80, 25
# CP437 glyphs for the control-code range, as the PC text screen shows them
CP437_LOW = '\u0000\u263a\u263b\u2665\u2666\u2663\u2660\u2022\u25d8\u25cb\u25d9\u2642\u2640\u266a\u266b\u263c\u25ba\u25c4\u2195\u203c\u00b6\u00a7\u25ac\u21a8\u2191\u2193\u2192\u2190\u221f\u2194\u25b2\u25bc'
LOAD_SEG = 0x1000          # same as the Ghidra import: code seg 1000, data seg 1f84


class Dos:
    def __init__(self, a):
        self.a = a
        self.keys = list(parse_keys(a.keys))
        self.screen = [[' '] * COLS for _ in range(ROWS)]
        self.attr = [[7] * COLS for _ in range(ROWS)]       # the BIOS attribute of each cell (int 10h AH=09 sets it; text and AH=0A keep it)
        self.attrs = []
        self.cx = self.cy = 0
        self.files = {}      # handle -> file object
        self.nexth = 5
        self.log = []
        self.exit_code = None
        self.out_of_keys = False
        self.nkeys = 0
        self.unknown = set()
        self.snaps = []
        self.bot = None
        self.pressed = list(self.keys)
        self.record = []
        self.monl = open(a.monlog, 'w') if a.monlog else None
        self.t = [int(x) for x in a.time.replace('.', ':').split(':')]   # H M S C

    # ---- screen ----------------------------------------------------------
    def glyph(self, ch):
        return CP437_LOW[ord(ch)] if 0 < ord(ch) < 32 and ch not in '\r\n\b\a' else ch

    def putc(self, ch):
        if ch == '\r': self.cx = 0
        elif ch == '\n': self.linefeed()
        elif ch == '\b': self.cx = max(0, self.cx - 1)
        elif ch == '\a': pass
        elif ch == '\t':                         # the DOS console expands a tab to spaces up to the next multiple of 8
            for _ in range(8 - self.cx % 8):
                self.putc(' ')
        else:
            self.screen[self.cy][self.cx] = self.glyph(ch)
            self.cx += 1
            if self.cx >= COLS:
                self.cx = 0
                self.linefeed()

    def linefeed(self):
        if self.cy == ROWS - 1:
            self.screen.pop(0)
            self.screen.append([' '] * COLS)
            self.attr.pop(0)
            self.attr.append([7] * COLS)
        else:
            self.cy += 1

    def scroll(self, n, top, left, bot, right, up=True):
        if n == 0:
            n = bot - top + 1
        for _ in range(n):
            if up:
                for r in range(top, bot):
                    self.screen[r][left:right + 1] = self.screen[r + 1][left:right + 1]
                    self.attr[r][left:right + 1] = self.attr[r + 1][left:right + 1]
                self.screen[bot][left:right + 1] = [' '] * (right - left + 1)
                self.attr[bot][left:right + 1] = [7] * (right - left + 1)
            else:
                for r in range(bot, top, -1):
                    self.screen[r][left:right + 1] = self.screen[r - 1][left:right + 1]
                    self.attr[r][left:right + 1] = self.attr[r - 1][left:right + 1]
                self.screen[top][left:right + 1] = [' '] * (right - left + 1)
                self.attr[top][left:right + 1] = [7] * (right - left + 1)

    def attr_text(self):
        """One hex digit per cell, 25 rows of 80: the foreground colour (0-f) of the cell; blank cells count as 7."""
        return ''.join('%x' % (7 if self.screen[r][c] == ' ' else self.attr[r][c] & 15) for r in range(ROWS) for c in range(COLS))

    def text(self):
        return '\n'.join(''.join(r).rstrip() for r in self.screen) + '\ncursor=(%d,%d)' % (self.cx, self.cy)

    def dump(self, label=''):
        w = sys.stdout
        w.write('+' + '-' * COLS + '+  ' + label + '\n')
        for r in range(ROWS):
            w.write('|' + ''.join(self.screen[r]) + '|\n')
        w.write('+' + '-' * COLS + '+  cursor=(%d,%d)\n' % (self.cx, self.cy))
        w.flush()

    # ---- path mapping ----------------------------------------------------
    def hostpath(self, dosname):
        n = dosname.replace('\\', '/').lstrip('/')
        base = os.path.abspath(self.a.dir)
        p = os.path.join(base, n)
        # case-insensitive match like DOS
        d, f = os.path.split(p)
        if os.path.isdir(d):
            for e in os.listdir(d):
                if e.lower() == f.lower():
                    return os.path.join(d, e)
        return p.lower() if not os.path.exists(p) else p


def parse_keys(s):
    i = 0
    while i < len(s):
        c = s[i]
        if c == '\\' and i + 1 < len(s):
            n = s[i + 1]
            if n == 'n': yield 0x0d; i += 2; continue
            if n == 'e': yield 0x1b; i += 2; continue
            if n == 't': yield 0x09; i += 2; continue
            if n == '\\': yield 0x5c; i += 2; continue
            if n == 'x': yield int(s[i + 2:i + 4], 16); i += 4; continue
        if c == '^' and i + 1 < len(s):
            yield ord(s[i + 1]) & 0x1f; i += 2; continue
        yield ord(c); i += 1


def load(uc, path, dos):
    d = open(path, 'rb').read()
    (_, lastp, pages, nrel, hdrp, minalloc, maxalloc, ss, sp, _, ip, cs, relocoff) = \
        struct.unpack('<2sHHHHHHHHHHHH', d[:26])[0:13]
    hdr = hdrp * 16
    size = (pages - 1) * 512 + (lastp or 512) - hdr
    image = d[hdr:hdr + size]
    uc.mem_map(0, 0xC0000)
    uc.mem_write(LOAD_SEG * 16, image)
    for i in range(nrel):
        off, seg = struct.unpack('<HH', d[relocoff + 4 * i:relocoff + 4 * i + 4])
        addr = (LOAD_SEG + seg) * 16 + off
        w = struct.unpack('<H', bytes(uc.mem_read(addr, 2)))[0]
        uc.mem_write(addr, struct.pack('<H', (w + LOAD_SEG) & 0xffff))
    psp = LOAD_SEG - 0x10
    envseg = 0x0800
    env = b''.join(e.encode() + b'\0' for e in dos.a.env) + b'\0' + struct.pack('<H', 1) + b'C:\\HACK.EXE\0'
    uc.mem_write(envseg * 16, env)
    uc.mem_write(psp * 16, b'\xcd\x20')
    uc.mem_write(psp * 16 + 0x2c, struct.pack('<H', envseg))
    uc.mem_write(psp * 16 + 0x80, b'\x00\r')
    uc.mem_write(psp * 16 + 2, struct.pack('<H', 0x9fff))       # top of memory
    uc.reg_write(UC_X86_REG_CS, (LOAD_SEG + cs) & 0xffff)
    uc.reg_write(UC_X86_REG_IP, ip)
    uc.reg_write(UC_X86_REG_SS, (LOAD_SEG + ss) & 0xffff)
    uc.reg_write(UC_X86_REG_SP, sp)
    uc.reg_write(UC_X86_REG_DS, psp)
    uc.reg_write(UC_X86_REG_ES, psp)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', required=True)
    ap.add_argument('--dir', required=True)
    ap.add_argument('--keys', default='')
    ap.add_argument('--time', default='12:00:00.00')
    ap.add_argument('--env', action='append', default=[])
    ap.add_argument('--dump-each', action='store_true', help='dump screen after every key')
    ap.add_argument('--max-insns', type=int, default=400_000_000)
    ap.add_argument('--trace-calls', action='store_true')
    ap.add_argument('--rnglog', help='log every call of the EXE rn2 (f616): n, state, caller')
    ap.add_argument('--monlog', help='dump the monster list at every key request')
    ap.add_argument('--bot', type=int, default=0, help='let tools/bot.py play for N keys after --keys (seeded by --botseed)')
    ap.add_argument('--botseed', type=int, default=1)
    ap.add_argument('--keys-out', help='write all keys that were pressed (for replay on the new build)')
    ap.add_argument('--godhp', type=int, default=0, help='test hook: set HP/max HP to N at every key request')
    ap.add_argument('--dive', type=int, default=0, help='test hook: every N keys, put the player on the down stairs and press >')
    ap.add_argument('--crlog', help='log the level map at every create_room (f734d) call')
    ap.add_argument('--attrs', help='write JSON list of the colour of every cell (25x80 hex digits) per key request, like --snap')
    ap.add_argument('--snap', help='write JSON list of screens, one per key request')
    ap.add_argument('--objlog', help='write the floor object list (pos,olet,otyp,ofl;...), one line per key request')
    ap.add_argument('--levllog', help='write the 3680 bytes of the map (levl[]) as hex, one line per key request')
    ap.add_argument('--state', help='write one line per key request with the scalar globals of tools/state_vars.json (name=value, 16-bit)')
    a = ap.parse_args()
    os.makedirs(a.dir, exist_ok=True)
    dos = Dos(a)
    uc = Uc(UC_ARCH_X86, UC_MODE_16)
    load(uc, a.exe, dos)

    def R(r): return uc.reg_read(r)
    def W(r, v): uc.reg_write(r, v & 0xffff)

    def setcf(c):
        f = R(UC_X86_REG_EFLAGS)
        uc.reg_write(UC_X86_REG_EFLAGS, (f | 1) if c else (f & ~1))

    def setzf(z):
        f = R(UC_X86_REG_EFLAGS)
        uc.reg_write(UC_X86_REG_EFLAGS, (f | 0x40) if z else (f & ~0x40))

    def mem(seg, off, n): return bytes(uc.mem_read(((seg << 4) + off) & 0xfffff, n))

    def cstr(seg, off, term=b'\0'):
        out = b''
        while True:
            b = mem(seg, off + len(out), 1)
            if b == term: return out
            out += b
            if len(out) > 300: return out

    def tr(*x):
        if a.trace_calls: sys.stderr.write('[key %d] %s\n' % (dos.nkeys, ' '.join(str(i) for i in x)))

    def int21(uc):
        ah = (R(UC_X86_REG_AX) >> 8) & 0xff
        al = R(UC_X86_REG_AX) & 0xff
        ds = R(UC_X86_REG_DS); dx = R(UC_X86_REG_DX); cx = R(UC_X86_REG_CX); bx = R(UC_X86_REG_BX)
        if ah in (0x06, 0x07, 0x08, 0x01):
            if ah == 0x06 and (dx & 0xff) != 0xff:
                dos.putc(chr(dx & 0xff)); return
            if not dos.keys and a.bot and dos.nkeys < len(dos.pressed) + a.bot:
                if dos.bot is None:
                    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
                    from bot import Bot
                    dos.bot = Bot(a.botseed)
                rows = [''.join(r) for r in dos.screen]
                dos.keys.append(dos.bot.key(rows))
            if not dos.keys:
                dos.out_of_keys = True
                if ah == 0x06:
                    setzf(True); return
                uc.emu_stop(); return
            if a.dive and dos.nkeys > 20 and dos.nkeys % a.dive == 0:
                dsb = R(UC_X86_REG_DS) << 4
                dn = struct.unpack('<H', bytes(uc.mem_read(dsb + 0x4600, 2)))[0]
                if dn:
                    uc.mem_write(dsb + 0x485e, struct.pack('<H', dn))
                    if a.bot: dos.keys.insert(0, ord('>'))        # replays already contain the recorded '>'
            if a.godhp: uc.mem_write((R(UC_X86_REG_DS) << 4) + 0x4874, struct.pack('<HH', a.godhp, a.godhp))
            if a.snap: dos.snaps.append(dos.text())
            if a.attrs: dos.attrs.append(dos.attr_text())
            if a.state:
                dsb = R(UC_X86_REG_DS) << 4
                cells = bytes(uc.mem_read(dsb + 0x379e, 3680))
                p_ = struct.unpack('<H', bytes(uc.mem_read(dsb + 0x4602, 2)))[0]; mt = ''
                while p_ and len(mt) < 20000:
                    nx, pos, b4, b5 = struct.unpack('<HHBB', bytes(uc.mem_read(dsb + p_, 6)))
                    mlet = bytes(uc.mem_read(dsb + p_ + 8, 1))[0]; hp = struct.unpack('<h', bytes(uc.mem_read(dsb + p_ + 0x18, 2)))[0]
                    mt += '%d,%c,%02x,%02x,%d;' % (((pos - 0x379e) // 2) if pos else 0, chr(mlet) if mlet else '?', b4, b5, hp)
                    p_ = nx
                o_ = struct.unpack('<H', bytes(uc.mem_read(dsb + 0x4608, 2)))[0]; ot = ''
                while o_ and len(ot) < 40000:
                    nx, pos, olet, otyp, ofl = struct.unpack('<HHBBH', bytes(uc.mem_read(dsb + o_, 8)))
                    ot += '%d,%02x,%d,%04x;' % (((pos - 0x379e) // 2) if pos else 0, olet, otyp, ofl)
                    o_ = nx
                if a.objlog: olf.write(ot + '\n')
                stf.write(' '.join('%s=%d' % (v['name'], struct.unpack('<H', bytes(uc.mem_read(dsb + v['offset'], 2)))[0]) for v in sv)
                          + ' levl=%08x mons=%08x objs=%08x \n' % (zlib.crc32(cells), zlib.crc32(mt.encode()), zlib.crc32(ot.encode())))
                if a.levllog: llf.write(cells.hex() + '\n')
            if a.rnglog: rl.write('KEY %d\n' % dos.nkeys)
            if a.monlog:
                ds = R(UC_X86_REG_DS); p_ = struct.unpack('<H', mem(ds, 0x4602, 2))[0]; out = []
                while p_ and len(out) < 200:
                    nx, pos, b4, b5 = struct.unpack('<HHBB', mem(ds, p_, 6))
                    mlet = mem(ds, p_ + 8, 1)[0]
                    hp = struct.unpack('<h', mem(ds, p_ + 0x18, 2))[0]
                    idx = (pos - 0x379e) // 2
                    out.append('%d,%d,%c,%02x,%02x,%d' % (idx // 23, idx % 23, chr(mlet) if mlet else '?', b4, b5, hp))
                    p_ = nx
                extra = struct.unpack('<HHHH', mem(ds, 0x48b0, 8))
                dos.monl.write('R%d,%d,%d,%d|' % extra + ';'.join(out) + (';' if out else '') + '\n')
            k = dos.keys.pop(0); dos.nkeys += 1; dos.record.append(k)
            W(UC_X86_REG_AX, (ah << 8) | k)
            if ah == 0x06: setzf(False)
            if ah == 0x01: dos.putc(chr(k))
            if a.dump_each: dos.dump('after key %d (0x%02x)' % (dos.nkeys, k))
        elif ah == 0x02:
            dos.putc(chr(dx & 0xff))
        elif ah == 0x09:
            dos.__dict__.setdefault('dirty', True)
            for c in cstr(ds, dx, b'$'): dos.putc(chr(c))
        elif ah == 0x0b:
            W(UC_X86_REG_AX, (ah << 8) | (0xff if dos.keys else 0))
        elif ah == 0x0c:
            W(UC_X86_REG_AX, al)       # flush + function; ignore
        elif ah == 0x25 or ah == 0x35:
            if ah == 0x35: W(UC_X86_REG_BX, 0); uc.reg_write(UC_X86_REG_ES, 0)
        elif ah == 0x2a:
            W(UC_X86_REG_CX, 2026); W(UC_X86_REG_DX, (12 << 8) | 29); W(UC_X86_REG_AX, 2)
        elif ah == 0x2c:
            h, m, s, c = dos.t
            W(UC_X86_REG_CX, (h << 8) | m); W(UC_X86_REG_DX, (s << 8) | c)
        elif ah == 0x30:
            W(UC_X86_REG_AX, 0x1e03)        # DOS 3.30
            W(UC_X86_REG_BX, 0); W(UC_X86_REG_CX, 0)
        elif ah == 0x33:
            W(UC_X86_REG_DX, 0)
        elif ah == 0x3c or ah == 0x3d:
            name = cstr(ds, dx).decode('latin1')
            hp = dos.hostpath(name)
            try:
                if ah == 0x3c:
                    f = open(hp, 'w+b')
                else:
                    mode = al & 3
                    f = open(hp, 'rb' if mode == 0 else 'r+b')
                h = dos.nexth; dos.nexth += 1
                dos.files[h] = f
                W(UC_X86_REG_AX, h); setcf(False)
                dos.log.append(('open' if ah == 0x3d else 'create', name, h))
            except OSError:
                W(UC_X86_REG_AX, 2); setcf(True)
                dos.log.append(('open-FAIL' if ah == 0x3d else 'create-FAIL', name))
        elif ah == 0x3e:
            f = dos.files.pop(bx, None)
            if f: f.close()
            setcf(False)
        elif ah == 0x3f:
            f = dos.files.get(bx)
            if bx == 0 or f is None:
                if bx == 0 and dos.keys:
                    k = dos.keys.pop(0); uc.mem_write((ds << 4) + dx, bytes([k])); W(UC_X86_REG_AX, 1)
                else:
                    W(UC_X86_REG_AX, 0)
            else:
                data = f.read(cx); uc.mem_write(((ds << 4) + dx) & 0xfffff, data)
                W(UC_X86_REG_AX, len(data))
            setcf(False)
        elif ah == 0x40:
            data = mem(ds, dx, cx)
            if bx in (1, 2):
                for c in data.decode('cp437'): dos.putc(c)
            else:
                f = dos.files.get(bx)
                if f: f.write(data)
            W(UC_X86_REG_AX, cx); setcf(False)
        elif ah == 0x41:
            name = cstr(ds, dx).decode('latin1')
            try:
                os.unlink(dos.hostpath(name)); setcf(False)
            except OSError:
                W(UC_X86_REG_AX, 2); setcf(True)
            dos.log.append(('unlink', name))
        elif ah == 0x42:
            f = dos.files.get(bx)
            off = (cx << 16) | dx
            if f:
                f.seek(off, al); pos = f.tell()
                W(UC_X86_REG_DX, pos >> 16); W(UC_X86_REG_AX, pos & 0xffff)
            setcf(False)
        elif ah == 0x44:
            W(UC_X86_REG_DX, 0x80D3 if bx < 3 else 0); setcf(False)   # ioctl: bx<3 = character device
        elif ah == 0x4a or ah == 0x48 or ah == 0x49:
            if ah == 0x48: W(UC_X86_REG_AX, 0x3000)
            setcf(False)
        elif ah == 0x4c:
            dos.exit_code = al; uc.emu_stop()
        elif ah == 0x3b or ah == 0x47 or ah == 0x0e or ah == 0x19:
            setcf(False)
        else:
            dos.unknown.add(('21h', hex(ah)))

    def int10(uc):
        ax = R(UC_X86_REG_AX); ah = ax >> 8; al = ax & 0xff
        bx = R(UC_X86_REG_BX); cx = R(UC_X86_REG_CX); dx = R(UC_X86_REG_DX)
        tr('int10 ah=%02x al=%02x bx=%04x cx=%04x dx=%04x' % (ah, al, bx, cx, dx), 'cur=(%d,%d)' % (dos.cx, dos.cy))
        if ah == 0x00:
            dos.screen = [[' '] * COLS for _ in range(ROWS)]; dos.attr = [[7] * COLS for _ in range(ROWS)]; dos.cx = dos.cy = 0
        elif ah == 0x01:
            pass
        elif ah == 0x02:
            dos.cy, dos.cx = min(dx >> 8, ROWS - 1), min(dx & 0xff, COLS - 1)
        elif ah == 0x03:
            W(UC_X86_REG_DX, (dos.cy << 8) | dos.cx); W(UC_X86_REG_CX, 0x0607)
        elif ah in (0x06, 0x07):
            dos.scroll(al, cx >> 8, cx & 0xff, dx >> 8, dx & 0xff, up=(ah == 0x06))
        elif ah in (0x09, 0x0a):
            g = dos.glyph(bytes([al]).decode('cp437'))
            for i in range(max(1, cx)):          # repeat count, no cursor advance, clipped at end of line
                if dos.cx + i < COLS:
                    dos.screen[dos.cy][dos.cx + i] = g
                    if ah == 0x09: dos.attr[dos.cy][dos.cx + i] = bx & 0xff
        elif ah == 0x0e:
            dos.putc(bytes([al]).decode('cp437'))
        elif ah == 0x0f:
            W(UC_X86_REG_AX, (COLS << 8) | 3); W(UC_X86_REG_BX, 0)
        elif ah == 0x08:
            W(UC_X86_REG_AX, (0x07 << 8) | ord(dos.screen[dos.cy][dos.cx].encode('cp437', 'replace')[0:1] or b' '))
        else:
            dos.unknown.add(('10h', hex(ah)))

    def intr(uc, intno, ud):
        if intno == 0x21: int21(uc)
        elif intno == 0x10: int10(uc)
        else:
            dos.unknown.add(('int', hex(intno)))
            if intno == 0 and not hasattr(dos, 'div0'):
                dos.div0 = (R(UC_X86_REG_CS) - LOAD_SEG, R(UC_X86_REG_IP), R(UC_X86_REG_AX), R(UC_X86_REG_DX), R(UC_X86_REG_CX))
                sys.stderr.write('DIVIDE ERROR at code offset %04x (ax=%04x dx=%04x cx=%04x) caller di=%04x\n' % (dos.div0[1], dos.div0[2], dos.div0[3], dos.div0[4], R(UC_X86_REG_DI)))

    uc.hook_add(UC_HOOK_INTR, intr)
    if a.crlog:
        crf = open(a.crlog, 'w')
        def crhook(uc, addr, size, ud):
            ss, sp, ds = R(UC_X86_REG_SS), R(UC_X86_REG_SP), R(UC_X86_REG_DS)
            _, p1, p2, p3, p4 = struct.unpack('<5H', mem(ss, sp, 10))
            cells = mem(ds, 0x379e, 1840 * 2)
            crf.write('%d %d %d %d %s\n' % (p1 - 0, p2, p3, p4, ''.join('%x%x' % (cells[i + 1] & 7, 0) for i in range(0, len(cells), 2))))
        uc.hook_add(UC_HOOK_CODE, crhook, begin=LOAD_SEG * 16 + 0x734d, end=LOAD_SEG * 16 + 0x734d)
    stf = open(a.state, 'w') if a.state else None
    llf = open(a.levllog, 'w') if a.levllog else None
    olf = open(a.objlog, 'w') if a.objlog else None
    sv = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'state_vars.json'))) if a.state else []
    if a.rnglog:
        rl = open(a.rnglog, 'w')
        def rnghook(uc, addr, size, ud):      # at f631: cx = n, ds:4fa8 = state after the step, di = caller
            ds = R(UC_X86_REG_DS)
            st = struct.unpack('<H', mem(ds, 0x4fa8, 2))[0]
            rl.write('%d %d %04x\n' % (R(UC_X86_REG_CX), st, R(UC_X86_REG_DI)))
        uc.hook_add(UC_HOOK_CODE, rnghook, begin=LOAD_SEG * 16 + 0xf631, end=LOAD_SEG * 16 + 0xf632)
    try:
        uc.emu_start((R(UC_X86_REG_CS) << 4) + R(UC_X86_REG_IP), 0, count=a.max_insns)
    except UcError as e:
        sys.stderr.write('emulation error: %s at cs:ip=%04x:%04x\n' % (e, R(UC_X86_REG_CS), R(UC_X86_REG_IP)))
    if a.rnglog: rl.close()
    if a.crlog: crf.close()
    if dos.monl: dos.monl.close()
    if a.keys_out: open(a.keys_out, 'w').write(''.join('\\x%02x' % k for k in dos.record))
    for f in dos.files.values():
        f.close()
    if stf: stf.close()
    if llf: llf.close()
    if olf: olf.close()
    if a.snap:
        dos.snaps.append(dos.text()); json.dump(dos.snaps, open(a.snap, 'w'))
    if a.attrs:
        dos.attrs.append(dos.attr_text()); json.dump(dos.attrs, open(a.attrs, 'w'))
    dos.dump('final; keys used=%d exit=%s out_of_keys=%s' % (dos.nkeys, dos.exit_code, dos.out_of_keys))
    for l in dos.log: sys.stderr.write('file: %r\n' % (l,))
    if dos.unknown: sys.stderr.write('unhandled: %s\n' % sorted(dos.unknown))


if __name__ == '__main__':
    main()
