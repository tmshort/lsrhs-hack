#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# usage: tools/compare.sh 'KEYS' [HH:MM:SS.CC]   -- runs HACK.EXE (emulated) and ./hack_test, diffs the screens
cd "$(dirname "$0")/.." || exit 1
KEYS="$1"; T="${2:-12:00:00.00}"
HENV='HACK=name Todd,takeask,passgo,istring bruvxxxAAA'
rm -rf run/exe run/new; mkdir -p run/exe run/new
cp ../HACKINFO.TXT ../MOVES ../MOVES.1 run/exe/; cp data/* run/new/ 2>/dev/null
.venv/bin/python tools/dosrun.py --exe ../HACK.EXE --dir run/exe --keys "$KEYS" --time "$T" --env "$HENV" > run/exe.txt 2> run/exe.err
.venv/bin/python tools/ptyrun.py --bin ./hack_test --dir run/new --keys "$KEYS" --time "$T" --env "$HENV" > run/new.txt 2> run/new.err
sed 's/ *|$/|/; s/  final.*//; s/  cursor.*//' run/exe.txt > run/exe.cmp
sed 's/ *|$/|/; s/  final.*//; s/  cursor.*//' run/new.txt > run/new.cmp
if diff run/exe.cmp run/new.cmp > run/diff.txt; then echo "SCREENS IDENTICAL"; else echo "SCREENS DIFFER:"; cat run/diff.txt; fi
