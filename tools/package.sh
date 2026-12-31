#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# Pack ./hack (built by make) with the data files into a release archive:  tools/package.sh VERSION OUTDIR
# The archive unpacks to hack-VERSION-OS-ARCH/ ; run ./hack from inside that directory (or set HACKDIR to it): the game looks for
# its data files in $HACKDIR, else the current directory.  Prints the path of the archive; a .sha256 file is written next to it.
set -e
cd "$(dirname "$0")/.."
VERSION=${1:?usage: tools/package.sh VERSION OUTDIR}
OUT=${2:?usage: tools/package.sh VERSION OUTDIR}
NAME=hack-$VERSION-$(uname -s | tr 'A-Z' 'a-z')-$(uname -m)
[ -x hack ] || { echo "hack not built: run make" >&2; exit 1; }
mkdir -p "$OUT"
mkdir "$OUT/$NAME"                     # fails if a previous staging directory is still there
FILES=""
for f in hack data/* README.md LICENSE; do
    cp "$f" "$OUT/$NAME/"
    FILES="$FILES $(basename "$f")"
done
( cd "$OUT" && tar czf "$NAME.tar.gz" "$NAME" )
for f in $FILES; do rm -f "$OUT/$NAME/$f"; done      # only the files copied above; the directory must then be empty
rmdir "$OUT/$NAME"
( cd "$OUT" && { shasum -a 256 "$NAME.tar.gz" 2>/dev/null || sha256sum "$NAME.tar.gz"; } > "$NAME.tar.gz.sha256" )
echo "$OUT/$NAME.tar.gz"
