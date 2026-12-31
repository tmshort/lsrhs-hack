#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# usage: par.sh binary nkeys mode seed...   run seeds 4-way parallel, print only anomalies
bin=$1; n=$2; mode=$3; shift 3
printf '%s\n' "$@" | xargs -P 4 -I{} sh -c "ASAN_OPTIONS=detect_leaks=0 python3 -I tools/smoke.py $bin $n {} $mode 2>&1 | grep -E 'SAN:|signal: [0-9]|exit status: [1-9]' | head -4 | sed 's/^/seed={} /' | cut -c1-230"
