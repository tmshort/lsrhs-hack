#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Replay recorded key files under the sanitizer build and report crashes.
usage: asanreplay.py FILE.keys [--time T]    (needs ./hack_tasan; env hooks GODHP/DIVE as used when recording)"""
import os, pty, select, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dosrun import parse_keys
f = sys.argv[1]; t = sys.argv[sys.argv.index('--time') + 1] if '--time' in sys.argv else '12:00:00.00'
keys = bytes(parse_keys(open(f).read()))
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
hd = os.path.join(root, 'run', 'as_' + os.path.basename(f)); os.makedirs(hd, exist_ok=True)
for n in os.listdir(os.path.join(root, 'data')):
    open(os.path.join(hd, n), 'wb').write(open(os.path.join(root, 'data', n), 'rb').read())
env = dict(os.environ, HACKDIR=hd, HACK='name Todd,takeask,passgo,istring bruvxxxAAA', HACK_CHARSET='utf8', TERM='xterm',
           HACK_GODHP='500', HACK_DIVE='60', HACK_DOSTIME=t, ASAN_OPTIONS='detect_leaks=0')
binp = os.path.join(root, 'hack_tasan')
pid, fd = pty.fork()
if pid == 0:
    os.chdir(hd); os.execve(binp, [binp], env)
out = b''
def drain(tm):
    global out
    end = time.time() + tm
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            try: d = os.read(fd, 65536)
            except OSError: return True
            if not d: return True
            out += d; end = time.time() + tm
    return False
drain(1.5); dead = False; sent = 0
for k in keys:
    try: os.write(fd, bytes([k]))
    except OSError: dead = True; break
    sent += 1
    if drain(0.03): dead = True; break
txt = out.decode('utf8', 'replace')
j = txt.find('ERROR: AddressSanitizer'); u = txt.find('runtime error')
print('%s: sent %d/%d keys%s' % (os.path.basename(f), sent, len(keys), '' if not dead else ' (process ended)'))
if j >= 0: print(txt[j:j + 900])
elif u >= 0: print(txt[max(0, u - 100):u + 500])
try: os.kill(pid, 9)
except OSError: pass
