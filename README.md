# HACK.EXE reconstruction

Portable C99 source recreated from Jay Fenlason's DOS port of Hack (`HACK.EXE`, Lattice C 2.1,
16-bit small model), by decompiling and re-reading the binary. It builds on macOS, Linux and BSD
and needs only a C compiler and a POSIX terminal (no curses; it drives the terminal with ANSI
escapes).

    make            # builds ./hack
    make play       # runs it in ./play (a scratch copy of the data files in data/)
    HACKDIR=/some/dir ./hack      # data/score/save files live in $HACKDIR (default: current dir)

Settings come from the `HACK` environment variable exactly as in the DOS `hack.bat`:

    HACK="name Todd,takeask,passgo,istring bruvxxxAAA" ./hack

Display: the game draws with IBM PC (CP437) characters. `HACK_CHARSET=utf8|ascii|cp437` picks how
they are shown (default: UTF-8 if the locale is UTF-8, otherwise plain ASCII).

Layout: `src/` (the game), `data/` (help text), `analysis/` (decompiler output, name tables, notes),
`tools/` (Ghidra scripts, test drivers), `PLAN.md` (status), `analysis/NOTES_integration.md`
(deliberate differences from the EXE).

Tests (need sanitizers): `make asan fuzz levtest`; `tools/par.sh`, `tools/fuzzlevels.sh`, `tools/savetest.py`.
