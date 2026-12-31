# Tools

## Setup for the comparison tools

The tools that run the original program need `HACK.EXE` (not part of this repository) and its data files
`HACKINFO.TXT`, `MOVES`, `MOVES.1` in the **parent directory** of the repository (`../HACK.EXE` ...), and a Python
environment with the Unicorn CPU emulator and pyte (a terminal emulator):

    python3 -m venv .venv
    .venv/bin/pip install unicorn pyte
    make testbin          # builds ./hack_test, the game with the test hooks

Run everything from the repository root.  `run/` is scratch space and is git-ignored.

## Comparing with HACK.EXE

| tool | what it does |
|---|---|
| `regress.py` | **The regression test.**  Replays the recorded sessions in `sessions/` (see `sessions/manifest.txt`) on `./hack_test` and compares every screen with HACK.EXE's.  `--quick` = 3 short sessions (~1 min), `--refresh` = regenerate HACK.EXE's screens (cached in `run/golden/`), `--jobs N`.  Run `make testbin` first. |
| `dosrun.py` | Runs the unmodified `HACK.EXE` headless: Unicorn x86 emulator with a small DOS/BIOS layer (the program uses only int 21h and int 10h).  Fixed clock, scripted keys, screen snapshots, RNG / monster / map logging, an optional bot.  |
| `ptyrun.py` | Runs `./hack_test` in a pseudo-terminal with the same scripted keys and clock and prints the 80x25 screen. |
| `stepcmp.py KEYS` | Runs both with the same keys and reports the first keystroke after which the screens differ. |
| `rngcmp.py KEYS` | Compares the sequence of `rn2` calls (argument and generator state) and names the EXE function that made the first differing call. |
| `botcmp.sh SEED NKEYS TIME` | Lets `bot.py` play HACK.EXE (diving through the dungeon), then replays its keys on the new build and compares. |
| `compare.sh`, `batch.sh`, `randkeys.py` | Quick one-off comparisons with scripted or random keys. |
| `bot.py` | The stair-diving bot used by `dosrun.py --bot`. |
| `sessions/` | Recorded key sequences (`*.keys`, escapes: `\n`, `\e`, `\xNN`, `^X`) and `manifest.txt` (clock and test hooks for each). |

Test hooks (compiled into `hack_test` only, selected by environment variables): `HACK_DOSTIME=H:M:S.C` (fixed DOS clock),
`HACK_GODHP=N` (set HP to N at every key request), `HACK_DIVE=N` (every N keys put the player on the down stairs),
`HACK_RNGLOG=file`, `HACK_MONLOG=file`, `HACK_CRLOG=file`.  `dosrun.py` has the matching options (`--time`, `--godhp`, `--dive`,
`--rnglog`, `--monlog`, `--crlog`).

## Other tests

| tool | what it does |
|---|---|
| `smoke.py`, `par.sh`, `runseeds.sh` | Random-key runs of `./hack` (or a sanitizer build) in a pty, reporting crashes. |
| `fuzzlevels.sh`, `levtest.c` | Start at depth N with many hit points (`make fuzz`); stress the level generator (`make levtest`). |
| `timertest.c`, `objtest.c`, `attacktest.c` | Unit tests that need no copy of the EXE: `make timertest` (cancelling the slow-poison timers), `make objtest` (the object type names in `hack.h` are the types the game prints) and `make attacktest` (every monster with an attack effect uses it; needs the test hooks, which log the special functions that run to `$HACK_FXLOG`). |
| `asanreplay.py FILE.keys` | Replays a recorded session under `./hack_tasan` (build: see below) and prints any sanitizer report. |
| `savetest.py` | Save and restore round trip: play, save with `S`, restart, compare the status line.  Needs pyte (`.venv/bin/python tools/savetest.py ./hack SEED`, with `data/moves` copied to `run/moves`); prints MATCH, MISMATCH or SKIP (the character died first). |

Sanitizer build with the test hooks: `make OBJDIR=obj_tasan BIN=hack_tasan CFLAGS="-std=c99 -O1 -g -DHACK_TESTHOOKS -fsanitize=address,undefined" hack_tasan`.

## Maintenance scripts

`gen_save_scalars.py` regenerates `src/save_scalars.h` (the list of globals written to a save file) from the externs in
`hack.h`; run it after adding, removing or renaming a global.  `rename_globals.py MAP` renames globals across the source.
`regen_analysis.sh` recreates the files extracted from `HACK.EXE` (`analysis/code.bin`, `ds.bin`, `ds_image.c`,
`ds_strings.txt`, `decomp.c`, `functions2.txt`) from your own copy of the EXE; the Ghidra half uses the scripts in `ghidra/`
(see `analysis/README.md`).  `match.py` is a leftover from the first analysis pass.
`first-pass/` is retired, see its README: do not run it.
