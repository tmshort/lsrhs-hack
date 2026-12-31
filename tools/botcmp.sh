#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# usage: tools/botcmp.sh BOTSEED NKEYS TIME   -- let the bot dive in the EXE, replay its keys on the new build, compare
cd "$(dirname "$0")/.." || exit 1
S="$1"; N="$2"; T="${3:-12:00:00.00}"
case "$S$N" in ""|*[!0-9]*) echo "usage: tools/botcmp.sh BOTSEED NKEYS [TIME]  (BOTSEED and NKEYS are numbers)" >&2; exit 2;; esac
H='HACK=name Todd,takeask,passgo,istring bruvxxxAAA'
mkdir -p "run/bc$S" && cp ../HACKINFO.TXT ../MOVES "run/bc$S/" 2>/dev/null
.venv/bin/python tools/dosrun.py --exe ../HACK.EXE --dir "run/bc$S" --keys 'enrQ\n' --bot "$N" --botseed "$S" --godhp 500 --dive 60 --time "$T" --keys-out "run/bc$S.keys" --env "$H" >/dev/null 2>"run/bc$S.err"
printf 'botseed=%s time=%s: ' "$S" "$T"; grep -o "DIVIDE ERROR" "run/bc$S".err | head -1 | tr '\n' ' '
.venv/bin/python tools/stepcmp.py "$(cat "run/bc$S.keys")" --godhp 500 --dive 60 --delay 0.05 --time "$T" --tag "bc$S" 2>&1 | sed -n 1,12p | tr '\n' '~' | cut -c1-600; echo
