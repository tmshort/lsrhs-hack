#!/bin/sh
# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE and README.md.
# usage: fuzzlevels.sh nkeys seedsPerLevel level...   (sanitizer build, survivable hero)
n=$1; k=$2; shift 2
for lev in "$@"; do
  seeds=$(seq 1 $k | sed "s/^/$((lev*1000))+/" | bc)
  HACK_FUZZ_LEVEL=$lev HACK_FUZZ_HP=900 tools/par.sh ./hack_fuzz $n chaos $seeds | sed "s/^/L$lev /"
done
