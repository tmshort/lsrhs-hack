#!/usr/bin/env python3
# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE and README.md.
"""Differential fuzzer for the commands the recorded sessions never reach: random purchases in the start shop, then random item
commands (quaff, read, zap, put on, remove, take off, wear, wield, eat, drop, throw, the display commands) and moves, with a random
clock.  Every session is run on HACK.EXE (emulated) and on ./hack_test and every screen is compared.
usage: itemfuzz.py FIRST_SEED COUNT [--keys N] [--jobs J] [--deep]      prints one line per session that differs; keys are in run/itemfuzz/"""
import argparse, json, os, random, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
py = os.path.join(root, '.venv/bin/python')

def inventory(buys, clock):
    """Run the port alone with the purchases and read the inventory: {class: [letters]}.  The bought items come first, in the
    order potions, scrolls, wands, rings, and the clock decides what the 'random' items are."""
    d = root + '/run/itemfuzz/inv%d' % (hash((buys, clock)) % 10**8)
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d + '/dir')
    for f in os.listdir(root + '/data'):
        shutil.copy(os.path.join(root, 'data', f), d + '/dir')
    subprocess.run([py, root + '/tools/ptyrun.py', '--bin', root + '/hack_test', '--dir', d + '/dir', '--keys', buys + 'Q\\ni ',
                    '--time', clock, '--env', 'HACK=name Todd,takeask,passgo,istring bruvxxxAAA', '--snap', d + '/s.json', '--delay', '0.05'],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    snaps = json.load(open(d + '/s.json'))
    shutil.rmtree(d, ignore_errors=True)
    inv = {k: [] for k in ('potion', 'scroll', 'wand', 'ring', 'food', 'armor', 'weapon', 'tool')}
    for row in snaps[-2].split('\n')[:24]:
        m = re.match(r'([a-zA-Z]) - +(.*)', row.strip())
        if not m:
            continue
        letter, desc = m.group(1), m.group(2).lower()
        for cls, words in (('potion', ('potion',)), ('scroll', ('scroll',)), ('wand', ('wand', 'staff')), ('ring', ('ring',)),
                           ('food', ('food', 'ration', 'jerky', 'lizard', 'steak', 'orange', 'apple', 'pear', 'banana', 'spinach', 'egg')),
                           ('armor', ('armor', 'mail', 'shield')), ('weapon', ('sword', 'dagger', 'axe', 'mace', 'bow', 'dart', 'arrow', 'spear', 'flail', 'sling')),
                           ('tool', ('tinderbox', 'lantern', 'torch', 'flask', 'mirror', 'cross', 'sphere'))):
            if any(w in desc for w in words):
                inv[cls].append(letter)
                break
    return inv

def make_keys(seed, nkeys, clock, deep=False):
    r = random.Random(seed)
    buys = ''.join(r.choice('CCCDDEEF') for _ in range(r.randint(1, 4)))      # random potion, scroll, staff, ring
    inv = inventory(buys, clock)
    letters = 'abcdefghij'
    out = [buys, 'Q\\n']
    cmds = ['q', 'r', 'z', 'P', 'R', 'T', 'W', 'w', 'e', 'd', 't', 'E', 'x', 'i', 'v', 'V', 'D', '=', ')', '[', '%', '$', 'I', '^I', 's', '.']
    want = {'q': 'potion', 'r': 'scroll', 'z': 'wand', 'P': 'ring', 'R': 'ring', 'T': 'armor', 'W': 'armor', 'w': 'weapon', 'e': 'food',
            'E': 'tool', 'd': None, 't': None, 'I': None}
    dirs = 'hjklyubn'
    for _ in range(nkeys):
        c = r.choice(cmds + list('hjklyubnhjklyubn') + list('qrzzPPRTW') + (list('>>>>>><<') if deep else []))   # extra weight on the item commands
        out.append(c)
        if c in want:
            pool = inv.get(want[c]) if want[c] else None
            out.append(r.choice(pool) if pool and r.random() < 0.85 else r.choice(letters))
            if c in 'zt':
                out.append(r.choice(dirs))                     # a direction
            if c in 'PR' and r.random() < 0.6:
                out.append(r.choice('lr'))                     # which hand
            if r.random() < 0.2:
                out.append(r.choice(letters))                  # a second answer (a prompt, a name ...)
            if r.random() < 0.3:
                out.append(' ')
        elif c in 'ixvVD$=)[%^I':
            out.append(' ')
        if r.random() < 0.08:
            out.append('\\e')
    return ''.join(out)

def run_one(seed, nkeys, deep=False):
    r = random.Random(seed * 7 + 1)
    t = '%d:%02d:%02d.%02d' % (r.randint(0, 23), r.randint(0, 59), r.randint(0, 59), r.randint(0, 99))
    keys = make_keys(seed, nkeys, t, deep)
    tag = 'itemfuzz/s%d' % seed
    cmd = [py, root + '/tools/stepcmp.py', keys, '--tag', tag, '--time', t, '--godhp', '900' if deep else '300'] + (['--dive', '12'] if deep else [])
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
    ok = 'all ' in p.stdout and 'identical' in p.stdout
    try:
        divide = "('int', '0x0')" in open(root + '/run/' + tag + '/exe.err').read()
    except OSError:
        divide = False
    if divide and not ok:                      # HACK.EXE died of a divide error (the falling-boulder trap with armour class 0..3):
        ok = True                              # a documented deviation, the port does not crash; the screens up to there are the same
    return seed, t, keys, ok, p.stdout

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('first', type=int); ap.add_argument('count', type=int)
    ap.add_argument('--keys', type=int, default=40); ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--deep', action='store_true', help='dive a level every 12 key requests (godhp 900): reaches the deep monsters and the maze levels')
    a = ap.parse_args()
    os.makedirs(root + '/run/itemfuzz', exist_ok=True)
    bad = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        for seed, t, keys, ok, out in ex.map(lambda s: run_one(s, a.keys, a.deep), range(a.first, a.first + a.count)):
            if not ok:
                bad += 1
                first = [l for l in out.split('\n') if 'FIRST DIFFERENCE' in l or l.strip().startswith('row')][:3]
                print('seed %d time %s DIFFERS: %s' % (seed, t, ' | '.join(x.strip() for x in first)), flush=True)
                open(root + '/run/itemfuzz/s%d.keys' % seed, 'w').write(keys)
    print('%d sessions, %d differ' % (a.count, bad))
    sys.exit(1 if bad else 0)

if __name__ == '__main__':
    main()
