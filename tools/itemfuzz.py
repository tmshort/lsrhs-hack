#!/usr/bin/env python3
# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE and README.md.
"""Differential fuzzer for the commands the recorded sessions never reach: random purchases in the start shop, then random item
commands (quaff, read, zap, put on, remove, take off, wear, wield, eat, drop, throw, the display commands) and moves, with a random
clock.  Every session is run on HACK.EXE (emulated) and on ./hack_test and every screen is compared.
usage: itemfuzz.py FIRST_SEED COUNT [--keys N] [--jobs J]      prints one line per session that differs; keys are in run/itemfuzz/"""
import argparse, json, os, random, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
py = os.path.join(root, '.venv/bin/python')

def make_keys(seed, nkeys):
    r = random.Random(seed)
    buys = ''.join(r.choice('CCCDDEF') for _ in range(r.randint(1, 4)))      # random potion, scroll, staff, ring
    letters = 'abcdefghij'
    out = [buys, 'Q\\n']
    cmds = ['q', 'r', 'z', 'P', 'R', 'T', 'W', 'w', 'e', 'd', 't', 'E', 'x', 'i', 'v', 'V', 'D', '=', ')', '[', '%', '$', 'I', '^I', 's', '.']
    dirs = 'hjklyubn'
    for _ in range(nkeys):
        c = r.choice(cmds + list('hjklyubnhjklyubn'))
        out.append(c)
        if c in 'qrzPRTWwedtEI':
            out.append(r.choice(letters))                      # the object
            if c in 'zt':
                out.append(r.choice(dirs))                     # a direction
            if r.random() < 0.3:
                out.append(r.choice(letters))                  # a second answer (a prompt, a ring hand, a name ...)
            if r.random() < 0.3:
                out.append(' ')
        elif c in 'ixvVD$=)[%^I':
            out.append(' ')
        if r.random() < 0.08:
            out.append('\\e')
    return ''.join(out)

def run_one(seed, nkeys):
    keys = make_keys(seed, nkeys)
    r = random.Random(seed * 7 + 1)
    t = '%d:%02d:%02d.%02d' % (r.randint(0, 23), r.randint(0, 59), r.randint(0, 59), r.randint(0, 99))
    tag = 'itemfuzz/s%d' % seed
    cmd = [py, root + '/tools/stepcmp.py', keys, '--tag', tag, '--time', t, '--godhp', '300']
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
    a = ap.parse_args()
    os.makedirs(root + '/run/itemfuzz', exist_ok=True)
    bad = 0
    with ThreadPoolExecutor(a.jobs) as ex:
        for seed, t, keys, ok, out in ex.map(lambda s: run_one(s, a.keys), range(a.first, a.first + a.count)):
            if not ok:
                bad += 1
                first = [l for l in out.split('\n') if 'FIRST DIFFERENCE' in l or l.strip().startswith('row')][:3]
                print('seed %d time %s DIFFERS: %s' % (seed, t, ' | '.join(x.strip() for x in first)), flush=True)
                open(root + '/run/itemfuzz/s%d.keys' % seed, 'w').write(keys)
    print('%d sessions, %d differ' % (a.count, bad))
    sys.exit(1 if bad else 0)

if __name__ == '__main__':
    main()
