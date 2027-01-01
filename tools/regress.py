#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Regression test: replay recorded key sessions on ./hack_test and compare every screen with what
HACK.EXE showed for the same keys.  The EXE's screens ("golden" files) are produced once by running the
original EXE in the emulator (tools/dosrun.py) and cached in run/golden/ (not committed).

usage: tools/regress.py [--refresh] [--quick] [--jobs N] [NAME ...]
   --refresh   regenerate the golden files from HACK.EXE
   --quick     only a few short sessions (fast check after each change)
Exit status 0 if every compared screen is identical.

Optional words after the five fields of a line in sessions/manifest.txt:
   moves=orig     run the new build with the original CP437 MOVES (../MOVES) instead of data/moves
   ignore=A,B,..  rows that contain one of the markers A, B ... (no spaces or commas) in both screens are not compared (an intended difference)
   exit=1         the game ends in this session: the last screen is the one after it exited, which the port scrolls up one
                  line and leaves the cursor on the bottom row (so the shell prompt starts on a fresh line)"""
import argparse, json, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
py = os.path.join(root, '.venv/bin/python')
testbin = os.path.join(root, os.environ.get('HACK_TESTBIN', 'hack_test'))      # `make coverage` runs these tools on hack_cov
env_hack = 'HACK=name Todd,takeask,passgo,istring bruvxxxAAA'
QUICK = ['bc3', 'bc7', 'r41']

def sessions():
    out = []
    for line in open(os.path.join(root, 'tools/sessions/manifest.txt')):
        line = line.split('#')[0].split()
        if len(line) >= 5:
            opts = dict(w.split('=', 1) for w in line[5:] if '=' in w)
            out.append(dict(name=line[0], time=line[1], godhp=line[2], dive=line[3], limit=int(line[4]),
                            moves=opts.get('moves', ''), ignore=opts.get('ignore', ''), exits=opts.get('exit') == '1'))
    return out

def keys_of(s):
    return open(os.path.join(root, 'tools/sessions', s['name'] + '.keys')).read().rstrip('\r\n')   # keys may end in spaces

def attrs_of(path):
    """The colour file next to a screens file: NAME.json -> NAME.attrs.json (one 25x80 string of hex digits per screen)."""
    return path[:-5] + '.attrs.json'

def golden(s, refresh):
    g = os.path.join(root, 'run/golden', s['name'] + '.json')
    if os.path.exists(g) and os.path.exists(attrs_of(g)) and not refresh:
        return g
    os.makedirs(os.path.dirname(g), exist_ok=True)
    d = os.path.join(root, 'run/golden_work', s['name']); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    for f in ('HACKINFO.TXT', 'MOVES', 'MOVES.1'):
        shutil.copy(os.path.join(root, '..', f), d)
    cmd = [py, root + '/tools/dosrun.py', '--exe', root + '/../HACK.EXE', '--dir', d, '--keys', keys_of(s),
           '--time', s['time'], '--env', env_hack, '--snap', g, '--attrs', attrs_of(g)]
    if s['godhp'] != '0': cmd += ['--godhp', s['godhp']]
    if s['dive'] != '0': cmd += ['--dive', s['dive']]
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return g

def run_new(s):
    d = os.path.join(root, 'run/regress', s['name']); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    for f in os.listdir(os.path.join(root, 'data')):
        shutil.copy(os.path.join(root, 'data', f), d)
    if s['moves'] == 'orig':
        shutil.copy(os.path.join(root, '..', 'MOVES'), os.path.join(d, 'moves'))
    out = d + '.json'
    env = dict(os.environ)
    for k in ('HACK_GODHP', 'HACK_DIVE'): env.pop(k, None)
    if s['godhp'] != '0': env['HACK_GODHP'] = s['godhp']
    if s['dive'] != '0': env['HACK_DIVE'] = s['dive']
    subprocess.run([py, root + '/tools/ptyrun.py', '--bin', testbin, '--dir', d, '--keys', keys_of(s),
                    '--time', s['time'], '--env', env_hack, '--snap', out, '--attrs', attrs_of(out), '--delay', '0.04'],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=env)
    return out

# Spelling mistakes of HACK.EXE that this reconstruction corrects on purpose (analysis/NOTES_integration.md, items 14 and 15).  The EXE's
# screens are corrected the same way before they are compared, and the cursor column is moved when the text in front of it changes length.
EXE_TYPOS = [("Its cursed!", "It's cursed!"), ("wizzes", "whizzes"), ("eyes gaze", "eye's gaze"), ("kriptonite", "kryptonite"),
             ("black onix", "black onyx"), ("berzerking", "berserking"), ("ressurection", "resurrection")]

def fix_exe_typos(screen):
    """The text of one screen snapshot (25 rows, then 'cursor=(x,y)') with the EXE's spelling mistakes corrected."""
    rows = screen.split('\n')
    m = re.match(r'cursor=\((\d+),(\d+)\)$', rows[-1])
    cx, cy = (int(m.group(1)), int(m.group(2))) if m else (-1, -1)
    for old, new in EXE_TYPOS:
        for r in range(len(rows) - 1):
            i = rows[r].find(old)
            while i >= 0:
                if r == cy and i < cx:
                    cx += len(new) - len(old)
                rows[r] = rows[r][:i] + new + rows[r][i + len(old):]
                i = rows[r].find(old, i + len(new))
    if m:
        rows[-1] = 'cursor=(%d,%d)' % (cx, cy)
    return '\n'.join(rows)

def ignored(s, row):
    """True if the row contains one of the session's ignore markers (ignore=A,B,...)."""
    return any(m and m in row for m in s['ignore'].split(','))

def check(s, g, npath):
    E = [fix_exe_typos(x) for x in json.load(open(g))]; N = json.load(open(npath))
    lim = s['limit'] or min(len(E), len(N))
    for i in range(min(lim, len(E), len(N))):
        e, n = E[i], N[i]
        if s['ignore']:                                   # blank the rows that are meant to differ
            e = '\n'.join('' if ignored(s, r) else r for r in e.split('\n'))
            n = '\n'.join('' if ignored(s, r) else r for r in n.split('\n'))
        if s['exits'] and i == min(lim, len(E), len(N)) - 1:   # the screen after the game exited: the port scrolled it up a line
            e = '\n'.join(e.split('\n')[1:25] + [''])          # (the cursor line is not compared: it is parked at the bottom row)
            n = '\n'.join(n.split('\n')[:25])
        if e != n:
            return '%-5s FAIL at screen %d of %d' % (s['name'], i, lim), (E[i], N[i])
    EA, NA = json.load(open(attrs_of(g))), json.load(open(attrs_of(npath)))       # the colours: compared where the text is
    for i in range(min(lim, len(E), len(N), len(EA), len(NA))):
        if s['exits'] and i == min(lim, len(E), len(N)) - 1:
            continue
        for r in range(25):
            if s['ignore'] and ignored(s, E[i].split('\n')[r]):
                continue
            if EA[i][r * 80:(r + 1) * 80] != NA[i][r * 80:(r + 1) * 80]:
                cols = [c for c in range(80) if EA[i][r * 80 + c] != NA[i][r * 80 + c]]
                return '%-5s FAIL (colours) at screen %d, row %d, columns %s' % (s['name'], i, r, cols[:8]), (
                    E[i].split('\n')[r] + '\n' + EA[i][r * 80:(r + 1) * 80], N[i].split('\n')[r] + '\n' + NA[i][r * 80:(r + 1) * 80])
    if len(N) < min(lim, len(E)):
        return '%-5s FAIL: new build stopped after %d screens (expected %d)' % (s['name'], len(N), lim), None
    return '%-5s ok (%d screens)' % (s['name'], min(lim, len(E), len(N))), None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('names', nargs='*'); ap.add_argument('--refresh', action='store_true')
    ap.add_argument('--quick', action='store_true'); ap.add_argument('--jobs', type=int, default=4)
    a = ap.parse_args()
    ss = [s for s in sessions() if (not a.names or s['name'] in a.names) and (not a.quick or s['name'] in QUICK)]
    if not os.path.exists(testbin):
        sys.exit(os.path.basename(testbin) + ' not built: run `make testbin`')
    with ThreadPoolExecutor(a.jobs) as ex:
        gold = list(ex.map(lambda s: golden(s, a.refresh), ss))
        news = list(ex.map(run_new, ss))
    bad = 0
    for s, g, n in zip(ss, gold, news):
        msg, detail = check(s, g, n)
        print(msg)
        if detail:
            bad += 1
            e, nn = detail
            for r, (x, y) in enumerate(zip(e.split('\n'), nn.split('\n'))):
                if x != y: print('    row %2d EXE: %s\n           NEW: %s' % (r, x, y))
        elif msg.split()[1] == 'FAIL': bad += 1
    print('PASS' if not bad else 'FAILED (%d sessions)' % bad)
    sys.exit(1 if bad else 0)

if __name__ == '__main__':
    main()
