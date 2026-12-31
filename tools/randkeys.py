#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Print a random key script for stepcmp.py.  usage: randkeys.py SEED N [SET]"""
import random, sys
seed, n = int(sys.argv[1]), int(sys.argv[2])
sets = {'move': 'hjklyubnhjklyubn', 'basic': 'hjklyubnhjklyubnsi.,', 'cmds': 'hjklyubnhjklyubnsi.,dwWtqrePT<>S'}
pool = sets[sys.argv[3] if len(sys.argv) > 3 else 'move']
r = random.Random(seed)
letters = 'abcdefghijklmnopqrstuvwxyzABCDEF'
buy = ''.join(r.choice(letters) for _ in range(r.randint(1, 5))) + 'Q\\n'
if len(sys.argv) > 4 and sys.argv[4] == 'fixed': buy = 'enrQ\\n'
print(buy + ''.join(r.choice(pool) for _ in range(n)))
