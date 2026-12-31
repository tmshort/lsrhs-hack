#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Compare the RNG call sequences of HACK.EXE (emulated) and ./hack_test for the same keys.
usage: rngcmp.py 'KEYS' [--time T]   -> prints the first call where (n, state) differ, with the
EXE caller (mapped to a function) and a backtrace of the new build."""
import argparse, os, shutil, subprocess, sys, bisect
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
py = os.path.join(root, '.venv/bin/python')
ap = argparse.ArgumentParser(); ap.add_argument('keys'); ap.add_argument('--time', default='12:00:00.00')
ap.add_argument('--env', default='HACK=name Todd,takeask,passgo,istring bruvxxxAAA'); ap.add_argument('--tag', default='rng'); ap.add_argument('--godhp', default=''); ap.add_argument('--dive', default='')
a = ap.parse_args()
run = os.path.join(root, 'run', a.tag); shutil.rmtree(run, ignore_errors=True)
os.makedirs(run + '/exe'); os.makedirs(run + '/new')
for f in ('HACKINFO.TXT', 'MOVES', 'MOVES.1'): shutil.copy(os.path.join(root, '..', f), run + '/exe')
for f in os.listdir(os.path.join(root, 'data')): shutil.copy(os.path.join(root, 'data', f), run + '/new')
subprocess.run([py, root + '/tools/dosrun.py', '--exe', root + '/../HACK.EXE', '--dir', run + '/exe', '--keys', a.keys,
                '--time', a.time, '--env', a.env, '--rnglog', run + '/exe.rng'] + (['--godhp', a.godhp] if a.godhp else []) + (['--dive', a.dive] if a.dive else []), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
env = dict(os.environ, HACK_RNGLOG=run + '/new.rng')
if a.godhp: env['HACK_GODHP'] = a.godhp
if a.dive: env['HACK_DIVE'] = a.dive
subprocess.run([py, root + '/tools/ptyrun.py', '--bin', root + '/hack_test', '--dir', run + '/new', '--keys', a.keys,
                '--time', a.time, '--env', a.env, '--delay', '0.05'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
E = [l.split() for l in open(run + '/exe.rng') if not l.startswith('KEY')]; N = [l.split() for l in open(run + '/new.rng') if not l.startswith('KEY')]
# function map from funcs.tsv (hex address, name)
fm = []
for l in open(root + '/analysis/funcs.tsv'):
    p = l.rstrip('\n').split('\t')
    try: fm.append((int(p[0], 16), p[1]))
    except Exception: pass
fm.sort()
def fn(addr):
    i = bisect.bisect_right([x[0] for x in fm], addr) - 1
    return '%s+0x%x' % (fm[i][1], addr - fm[i][0]) if i >= 0 else hex(addr)
print('rn2 calls: exe=%d new=%d' % (len(E), len(N)))
for i in range(min(len(E), len(N))):
    if E[i][:2] != N[i][:2]:
        print('FIRST RNG DIFFERENCE at call #%d: exe n=%s state=%s (caller %s) | new n=%s state=%s' % (
            i, E[i][0], E[i][1], fn(int(E[i][2], 16)), N[i][0], N[i][1]))
        for j in range(max(0, i - 4), i):
            print('   prev #%d: exe n=%s caller %s | new n=%s' % (j, E[j][0], fn(int(E[j][2], 16)), N[j][0]))
        print('(new build backtrace: rerun with HACK_RNGBT=%d)' % i)
        sys.exit(1)
print('RNG sequences identical for %d calls' % min(len(E), len(N)))
