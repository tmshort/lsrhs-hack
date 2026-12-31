#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Show which map cells differ between HACK.EXE and the port at a key request.  Run both with the map log
(dosrun.py --levllog FILE; HACK_LEVLLOG=FILE for ./hack_test) and give the two files.
usage: levldiff.py EXE_LEVL NEW_LEVL [KEY_REQUEST]      (default: the first key request at which the maps differ)"""
import sys
def rows(p): return [l.strip() for l in open(p) if l.strip()]
E, N = rows(sys.argv[1]), rows(sys.argv[2])
i = int(sys.argv[3]) if len(sys.argv) > 3 else next((k for k in range(min(len(E), len(N))) if E[k] != N[k]), None)
if i is None:
    print('maps identical at all %d key requests' % min(len(E), len(N))); sys.exit(0)
e, n = bytes.fromhex(E[i]), bytes.fromhex(N[i])
print('key request %d: cells that differ (x, y: EXE glyph/flags, NEW glyph/flags)' % i)
for c in range(0, len(e), 2):
    if e[c:c + 2] != n[c:c + 2]:
        idx = c // 2
        print('  x=%2d y=%2d: EXE %02x/%02x  NEW %02x/%02x' % (idx // 23, idx % 23, e[c], e[c + 1], n[c], n[c + 1]))
