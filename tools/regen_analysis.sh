#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
#
# Regenerate the files in analysis/ that are extracted from HACK.EXE (they are not kept in the repository):
#   code.bin       the code segment (63,552 bytes after the 512-byte MZ header)
#   ds.bin         the data segment (20,468 bytes)
#   ds_image.c     ds.bin as a C array (reference only, not compiled)
#   ds_strings.txt the NUL-terminated strings in the data segment: "offset text"
#   decomp.c       the Ghidra decompilation of all 291 functions
#   functions2.txt per function: size, callees and the strings it uses
#
# usage: tools/regen_analysis.sh [--no-ghidra] [path/to/HACK.EXE]     (default: ../HACK.EXE)
#
# The first four need only python3.  The last two need Ghidra (analyzeHeadless) and a JDK it accepts; the output
# was verified byte for byte with Ghidra 12.2 on OpenJDK 25 (other versions may decompile some functions differently).
# Set GHIDRA_ANALYZE_HEADLESS=/path/to/analyzeHeadless and JAVA_HOME if they are not found automatically.
set -e
cd "$(dirname "$0")/.."

GHIDRA=yes
if [ "$1" = "--no-ghidra" ]; then GHIDRA=no; shift; fi
EXE="${1:-../HACK.EXE}"
[ -f "$EXE" ] || { echo "regen_analysis: $EXE not found (give the path to HACK.EXE)" >&2; exit 2; }
[ "$(head -c 2 "$EXE")" = "MZ" ] || { echo "regen_analysis: $EXE is not a DOS executable" >&2; exit 2; }
mkdir -p analysis

echo "== byte slices, C dump and string listing"
python3 -I - "$EXE" analysis <<'PY'
import re, struct, sys
exe = open(sys.argv[1], "rb").read(); out = sys.argv[2]
hdr = struct.unpack("<H", exe[8:10])[0] * 16            # header size in bytes (512 for HACK.EXE)
CODE, DS = 0xf840, 20468                                  # segment sizes of this program
code, ds = exe[hdr:hdr + CODE], exe[hdr + CODE:hdr + CODE + DS]
if len(code) != CODE or len(ds) != DS:
    sys.exit("regen_analysis: this does not look like the HACK.EXE this repository was made from")
open(out + "/code.bin", "wb").write(code)
open(out + "/ds.bin", "wb").write(ds)
rows = ["  " + "".join("0x%02x," % b for b in ds[i:i + 24]) for i in range(0, len(ds), 24)]
open(out + "/ds_image.c", "w").write(
    "/* ds_image.c -- REFERENCE ONLY: verbatim data segment of HACK.EXE (20468 bytes, DS:0000..4ff3).\n"
    " * Not part of the build; use to resolve any table that globals.c does not yet decode. */\n"
    "const unsigned char ds_image[20468] = {\n" + "\n".join(rows) + "\n};\n")
lines, i = [], 0
while i < len(ds):                                        # printable runs that end in a NUL byte, 4 characters or more
    j = i
    while j < len(ds) and (32 <= ds[j] < 127 or ds[j] in (9, 10, 13)):
        j += 1
    if j < len(ds) and ds[j] == 0 and j - i >= 4:
        text = ds[i:j].decode("latin1").replace("\r", "\\r").replace("\n", "\\n").replace("\t", "\\t")
        lines.append("%04x %s" % (i, text))
    i = max(i, j) + 1
open(out + "/ds_strings.txt", "w").write("\n".join(lines) + "\n")
print("code.bin %d bytes, ds.bin %d bytes, ds_image.c, ds_strings.txt %d strings" % (len(code), len(ds), len(lines)))
PY

if [ "$GHIDRA" = "no" ]; then echo "(skipping Ghidra: decomp.c and functions2.txt not regenerated)"; exit 0; fi

HEADLESS="${GHIDRA_ANALYZE_HEADLESS:-$(command -v analyzeHeadless || true)}"
[ -n "$HEADLESS" ] || HEADLESS=/opt/homebrew/opt/ghidra/libexec/support/analyzeHeadless
[ -x "$HEADLESS" ] || { echo "regen_analysis: analyzeHeadless not found; set GHIDRA_ANALYZE_HEADLESS or use --no-ghidra" >&2; exit 2; }
if [ -z "$JAVA_HOME" ] && [ -d /opt/homebrew/opt/openjdk@25/libexec/openjdk.jdk/Contents/Home ]; then
  JAVA_HOME=/opt/homebrew/opt/openjdk@25/libexec/openjdk.jdk/Contents/Home
fi
[ -z "$JAVA_HOME" ] || { export JAVA_HOME; PATH="$JAVA_HOME/bin:$PATH"; export PATH; }

mkdir -p run
WORK="$(mktemp -d run/regen_analysis.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
mkdir "$WORK/proj" "$WORK/out"
SCRIPTS="$PWD/tools/ghidra"; OUT="$PWD/$WORK/out"

echo "== Ghidra: import and analyse"
"$HEADLESS" "$WORK/proj" hack -import "$EXE" -overwrite >/dev/null 2>"$WORK/log"  || { cat "$WORK/log" >&2; exit 1; }
echo "== Ghidra: find the functions that use Lattice's frame (Widen.java)"
"$HEADLESS" "$WORK/proj" hack -process "$(basename "$EXE")" -noanalysis -scriptPath "$SCRIPTS" -postScript Widen.java >"$WORK/log" 2>&1 || { cat "$WORK/log" >&2; exit 1; }
grep "Widen.java>" "$WORK/log" || true
echo "== Ghidra: link data-segment strings to functions (Strs.java)"
"$HEADLESS" "$WORK/proj" hack -process "$(basename "$EXE")" -noanalysis -scriptPath "$SCRIPTS" -postScript Strs.java "$OUT" >"$WORK/log" 2>&1 || { cat "$WORK/log" >&2; exit 1; }
echo "== Ghidra: decompile every function (DumpAll.java)"
"$HEADLESS" "$WORK/proj" hack -process "$(basename "$EXE")" -noanalysis -scriptPath "$SCRIPTS" -postScript DumpAll.java "$OUT" >"$WORK/log" 2>&1 || { cat "$WORK/log" >&2; exit 1; }
grep "DumpAll.java>" "$WORK/log" || true

cp "$OUT/decomp.c" "$OUT/functions2.txt" analysis/
echo "analysis/decomp.c: $(grep -c '^/\* ---- ' analysis/decomp.c) functions; analysis/functions2.txt: $(grep -c '^== ' analysis/functions2.txt) functions"
