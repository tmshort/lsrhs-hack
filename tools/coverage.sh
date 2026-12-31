#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# Run the recorded sessions and N random item sessions on ./hack_cov (built by `make coverage`) and report what ran.
set -e
cd "$(dirname "$0")/.."
N=${1:-40}
[ -x hack_cov ] || { echo "hack_cov not built: run make coverage" >&2; exit 1; }
if command -v llvm-cov >/dev/null 2>&1; then COV=llvm-cov; PROF=llvm-profdata
elif command -v xcrun >/dev/null 2>&1; then COV="xcrun llvm-cov"; PROF="xcrun llvm-profdata"
else echo "llvm-cov and llvm-profdata not found" >&2; exit 1; fi
rm -rf run/coverage; mkdir -p run/coverage
# %c: write the counters continuously, because the tools end the game by killing it
export LLVM_PROFILE_FILE="$PWD/run/coverage/%c%p.profraw"
export HACK_TESTBIN=hack_cov
.venv/bin/python tools/regress.py | tail -1
if [ "$N" -gt 0 ]; then .venv/bin/python tools/itemfuzz.py 100 "$N" --keys 60 --jobs 4 | tail -1; fi
$PROF merge -sparse run/coverage/*.profraw -o run/coverage/all.profdata
{
  $COV report hack_cov -instr-profile=run/coverage/all.profdata src/*.c
  echo
  echo "Functions never run:"
  $COV export hack_cov -instr-profile=run/coverage/all.profdata -format=text 2>/dev/null |
    python3 -I -c "
import json, sys, collections
d = json.load(sys.stdin)
m = collections.defaultdict(list)
for f in d['data'][0]['functions']:
    if f['count'] == 0 and f['filenames'][0].endswith('.c'):
        m[f['filenames'][0].split('/')[-1]].append(f['name'].split(':')[-1])
for k in sorted(m): print('  %-12s %s' % (k, ', '.join(sorted(m[k]))))
"
} | tee run/coverage/report.txt
