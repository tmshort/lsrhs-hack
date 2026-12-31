#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""Rename placeholder globals (gv_XXXX) to real names across src/.
usage: rename_globals.py MAPFILE      MAPFILE lines: gv_xxxx new_name   (# comments allowed)
- every `#define alias gv_xxxx` (a module-private nickname) is deleted and uses of the alias in that file
  are renamed to new_name too
- aborts without changing anything if new_name already exists as an identifier somewhere (unless it is such an alias)"""
import glob, re, sys
files = [f for f in glob.glob('src/*.c') + glob.glob('src/*.h') if not f.endswith('save_scalars.h')]
text = {f: open(f).read() for f in files}
mapping = {}
for l in open(sys.argv[1]):
    l = l.split('#')[0].split()
    if len(l) >= 2: mapping[l[0]] = l[1]
alias_re = re.compile(r'^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+\(?[ \t]*(gv_[0-9a-f]{4})[ \t]*\)?[ \t]*(/\*.*?\*/)?[ \t]*$', re.M)
aliases = {}   # (file, alias) -> gv
for f, t in text.items():
    for m in alias_re.finditer(t):
        if m.group(2) in mapping: aliases[(f, m.group(1))] = m.group(2)
# phase 1: replace aliases and gv names by unique tokens, drop the alias #defines
tok = {gv: '@@%s@@' % new for gv, new in mapping.items()}
out = {}
for f in files:
    t = alias_re.sub(lambda m: '' if m.group(2) in mapping else m.group(0), text[f])
    for (ff, alias), gv in aliases.items():
        if ff == f: t = re.sub(r'\b%s\b' % re.escape(alias), tok[gv], t)
    for gv in mapping: t = re.sub(r'\b%s\b' % gv, tok[gv], t)
    out[f] = t
# phase 2: any remaining plain occurrence of a new name is a real collision
bad = [(new, f) for new in set(mapping.values()) for f, t in out.items() if re.search(r'(?<!@)\b%s\b(?!@)' % re.escape(new), t)]
if bad:
    for b in bad: print('NAME COLLISION', b)
    sys.exit(1)
for f, t in out.items():
    t = re.sub(r'@@(\w+)@@', r'\1', t)
    t = re.sub(r'\n{3,}', '\n\n', t)
    if t != text[f]: open(f, 'w').write(t)
print('renamed', len(mapping), 'globals;', len(aliases), 'module-local aliases folded')
