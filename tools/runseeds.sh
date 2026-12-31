#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# usage: runseeds.sh binary nkeys seed...   (fresh run/ dir each time)
bin=$1; n=$2; shift 2
for s in "$@"; do
  find run -name 'level.*' -o -name hack.sav -o -name hack.lst | xargs rm -f 2>/dev/null
  ASAN_OPTIONS=detect_leaks=0:abort_on_error=0 UBSAN_OPTIONS=print_stacktrace=1 python3 -I tools/smoke.py $bin $n $s ${MODE:-move} 2>&1 | head -40 | tr '\n' ' '; echo " seed=$s"
done
