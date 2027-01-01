#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Run HACK.EXE (emulated) and ./hack_test with the same keys and report the first keystroke
after which the screens differ.   usage: stepcmp.py 'KEYS' [--time H:M:S.C] [--show N]"""
import argparse, json, os, shutil, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from regress import fix_exe_typos        # the EXE's spelling mistakes that are corrected on purpose
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
py = os.path.join(root, '.venv/bin/python')
testbin = os.path.join(root, os.environ.get('HACK_TESTBIN', 'hack_test'))      # `make coverage` runs these tools on hack_cov
ap = argparse.ArgumentParser(); ap.add_argument('keys'); ap.add_argument('--time', default='12:00:00.00')
ap.add_argument('--env', default='HACK=name Todd,takeask,passgo,istring bruvxxxAAA'); ap.add_argument('--tag', default='s')
ap.add_argument('--delay', default='0.12'); ap.add_argument('--godhp', default=''); ap.add_argument('--dive', default='')
a = ap.parse_args()
run = os.path.join(root, 'run', a.tag); shutil.rmtree(run, ignore_errors=True)
os.makedirs(run + '/exe'); os.makedirs(run + '/new')
for f in ('HACKINFO.TXT', 'MOVES', 'MOVES.1'): shutil.copy(os.path.join(root, '..', f), run + '/exe')
for f in os.listdir(os.path.join(root, 'data')): shutil.copy(os.path.join(root, 'data', f), run + '/new')
subprocess.run([py, root + '/tools/dosrun.py', '--exe', root + '/../HACK.EXE', '--dir', run + '/exe', '--keys', a.keys,
                '--time', a.time, '--env', a.env, '--snap', run + '/exe.json', '--state', run + '/exe.state'] + (['--godhp', a.godhp] if a.godhp else []) + (['--dive', a.dive] if a.dive else []), stdout=subprocess.DEVNULL, stderr=open(run + '/exe.err', 'w'))
os.environ['HACK_STATELOG'] = run + '/new.state'
os.environ['HACK_GODHP'] = a.godhp if a.godhp else ''
if not a.godhp: os.environ.pop('HACK_GODHP', None)
if a.dive: os.environ['HACK_DIVE'] = a.dive
else: os.environ.pop('HACK_DIVE', None)
subprocess.run([py, root + '/tools/ptyrun.py', '--bin', testbin, '--dir', run + '/new', '--keys', a.keys,
                '--time', a.time, '--env', a.env + ('' if not a.godhp else ''), '--snap', run + '/new.json', '--delay', a.delay], stdout=subprocess.DEVNULL, stderr=open(run + '/new.err', 'w'))
E = [fix_exe_typos(x) for x in json.load(open(run + '/exe.json'))]; N = json.load(open(run + '/new.json'))
print('snapshots: exe=%d new=%d' % (len(E), len(N)))
def state_report():
    if os.path.exists(run + '/exe.state') and os.path.exists(run + '/new.state'):
        r = subprocess.run([py, root + '/tools/statecmp.py', run + '/exe.state', run + '/new.state'], capture_output=True, text=True)
        print('state: ' + r.stdout.strip())

def same_after_exit(e, n):
    """The game ended and exited: the port then moves to the bottom row and writes a newline (so the shell prompt starts on a fresh
    line), which scrolls its screen up one line; the emulated DOS screen does not."""
    el, nl = e.split('\n'), n.split('\n')
    return el[0].startswith('Goodbye') and el[1:25] + [''] == nl[:25]

for i in range(min(len(E), len(N))):
    if E[i] != N[i] and not (i == len(E) - 1 and same_after_exit(E[i], N[i])):
        print('FIRST DIFFERENCE before key #%d (keys so far: %r)' % (i, a.keys[:0]))
        el, nl = E[i].split('\n'), N[i].split('\n')
        for r in range(max(len(el), len(nl))):
            x = el[r] if r < len(el) else ''; y = nl[r] if r < len(nl) else ''
            if x != y: print('  row %2d EXE: %s\n         NEW: %s' % (r, x, y))
        if i > 0: print('--- previous screen (identical in both):'); print(E[i - 1])
        state_report()
        sys.exit(1)
print('all %d snapshots identical' % min(len(E), len(N)))
state_report()
