#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Compare the state logs of HACK.EXE (dosrun.py --state) and ./hack_test (HACK_STATELOG): one line per key request, name=value for the
scalar globals of tools/state_vars.json.  Prints the first key request at which a variable differs and which ones.
Variables listed in tools/state_ignore.txt (the port stores them differently, e.g. a cell index where the EXE has an address) are skipped.
usage: statecmp.py EXE_LOG NEW_LOG [--all]      (--all: print every key request that differs, not only the first)"""
import os, sys
here = os.path.dirname(os.path.abspath(__file__))

def load(p):
    return [dict(kv.split('=') for kv in l.split()) for l in open(p) if l.strip()]

# cell positions: the port keeps an index into levl[], the EXE the address of the cell (0x379e + 2 * index; 0 = none)
POS = {v['name'] for v in __import__('json').load(open(here + '/state_vars.json')) if v.get('pos')}

def norm(name, val):
    if name in POS and val != '0':
        v = int(val)
        return str((v - 0x379e) // 2) if v >= 0x379e else val
    return val

def main():
    args = [x for x in sys.argv[1:] if not x.startswith('--')]
    E, N = load(args[0]), load(args[1])
    ign = set()
    if os.path.exists(here + '/state_ignore.txt'):
        ign = {l.split('#')[0].strip() for l in open(here + '/state_ignore.txt') if l.split('#')[0].strip()}
    shown = 0
    for i in range(min(len(E), len(N))):
        d = [(k, E[i][k], N[i].get(k)) for k in E[i] if k not in ign and norm(k, E[i][k]) != N[i].get(k)]
        if d:
            print('key request %d: %s' % (i, ', '.join('%s EXE=%s NEW=%s' % x for x in d)))
            shown += 1
            if '--all' not in sys.argv:
                break
    if not shown:
        print('state identical at all %d key requests (%d variables, %d ignored)' % (min(len(E), len(N)), len(E[0]) if E else 0, len(ign)))
    sys.exit(1 if shown else 0)

main()
