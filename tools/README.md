# Tools

## Setup for the comparison tools

The tools that run the original program need `HACK.EXE` (not part of this repository) and its data files
`HACKINFO.TXT`, `MOVES`, `MOVES.1` in the **parent directory** of the repository (`../HACK.EXE` ...), and a Python
environment (Python 3, tested with 3.15) with the Unicorn CPU emulator and pyte (a terminal emulator).  The game itself needs
none of this; `make analyze` and `make coverage` also need clang (`make warn` works with clang or GCC), and coverage needs `llvm-cov` and `llvm-profdata`, which come with
Xcode on macOS and with the `llvm` package on Linux):

    python3 -m venv .venv
    .venv/bin/pip install unicorn pyte
    make testbin          # builds ./hack_test, the game with the test hooks

Run everything from the repository root.  `run/` is scratch space and is git-ignored.

## Comparing with HACK.EXE

| tool | what it does |
|---|---|
| `regress.py` | **The regression test.**  Replays the recorded sessions in `sessions/` (see `sessions/manifest.txt`) on `./hack_test` and compares every screen with HACK.EXE's (after correcting the spelling mistakes that the reconstruction fixes on purpose, `EXE_TYPOS` in the script), and the colour of every cell (`dosrun.py --attrs`, `ptyrun.py --attrs`: 25x80 hex digits per screen, the BIOS attribute of the EXE and the SGR colour of the terminal).  `--quick` = 3 short sessions (~1 min), `--refresh` = regenerate HACK.EXE's screens (cached in `run/golden/`), `--jobs N`.  Run `make testbin` first. |
| `coverage.sh [N]` | Run by `make coverage [FUZZ=N]`: runs the recorded sessions and N random `itemfuzz.py` sessions on a coverage build (`hack_cov`, clang `-fprofile-instr-generate`) and prints which functions and lines ran (`run/coverage/report.txt`).  The tools take the binary from `HACK_TESTBIN` (default `hack_test`). |
| `dosrun.py` | Runs the unmodified `HACK.EXE` headless: Unicorn x86 emulator with a small DOS/BIOS layer (the program uses only int 21h and int 10h).  Fixed clock, scripted keys, screen snapshots, RNG / monster / map logging, an optional bot.  |
| `ptyrun.py` | Runs `./hack_test` in a pseudo-terminal with the same scripted keys and clock and prints the 80x25 screen. |
| `stepcmp.py KEYS` | Runs both with the same keys and reports the first keystroke after which the screens differ, and the first scalar global (of 85) that differs (see `statecmp.py`). |
| `statecmp.py EXE_LOG NEW_LOG` | Compares the state logs written by `dosrun.py --state` and by the test build (`HACK_STATELOG`): at every key request, the scalar globals listed in `state_vars.json` (generated from `hack.h` by `gen_state_vars.py`).  Cell addresses are converted to indexes; `state_ignore.txt` lists variables to skip.  Shows *why* two screens will differ before they do. |
| `levldiff.py EXE_LOG NEW_LOG` | Prints the map cells that differ between the logs written by `dosrun.py --levllog` and `HACK_LEVLLOG`, at the first key request where they differ. |
| `itemfuzz.py FIRST COUNT [--keys N] [--deep]` | Differential fuzzer: random purchases in the start shop and random item commands and moves (with the items it owns), run on HACK.EXE and the port, every screen compared.  `--deep` dives a level every 12 key requests to reach the deep monsters and maze levels.  A divide error in the EXE (the falling-boulder deviation) is not counted.  Differing sessions are listed and their keys saved in `run/itemfuzz/`. |
| `rngcmp.py KEYS` | Compares the sequence of `rn2` calls (argument and generator state) and names the EXE function that made the first differing call. |
| `botcmp.sh SEED NKEYS TIME` | Lets `bot.py` play HACK.EXE (diving through the dungeon), then replays its keys on the new build and compares. |
| `compare.sh`, `batch.sh`, `randkeys.py` | Quick one-off comparisons with scripted or random keys. |
| `bot.py` | The stair-diving bot used by `dosrun.py --bot`. |
| `sessions/` | Recorded key sequences (`*.keys`, escapes: `\n`, `\e`, `\xNN`, `^X`) and `manifest.txt` (clock and test hooks for each). |

Test hooks (compiled into `hack_test` only, selected by environment variables, all listed in the README under "Environment
variables"): `HACK_DOSTIME`, `HACK_GODHP`, `HACK_DIVE`, `HACK_RNGLOG`, `HACK_RNGBT`, `HACK_MONLOG`, `HACK_CRLOG`, `HACK_FXLOG`, `HACK_STATELOG`, `HACK_LEVLLOG`, `HACK_OBJLOG`.
`dosrun.py` has the matching options (`--time`, `--godhp`, `--dive`, `--rnglog`, `--monlog`, `--crlog`).

## Other tests

| tool | what it does |
|---|---|
| `smoke.py`, `par.sh`, `runseeds.sh` | Random-key runs of `./hack` (or a sanitizer build) in a pty, reporting crashes. |
| `fuzzlevels.sh`, `levtest.c` | Start at depth N with many hit points (`make fuzz`); stress the level generator (`make levtest`). |
| `timertest.c`, `objtest.c`, `attacktest.c` | Unit tests that need no copy of the EXE: `make timertest` (cancelling the slow-poison timers), `make objtest` (the object type names in `hack.h` are the types the game prints) and `make attacktest` (every monster with an attack effect uses it; needs the test hooks, which log the special functions that run to `$HACK_FXLOG`). |
| `crashtest.c` | Situations that used to crash, hang or read freed memory, one process each, with the sanitizers: `make crashtest` (one case: `./crashtest NAME`). |
| `asanreplay.py FILE.keys` | Replays a recorded session under `./hack_tasan` (build: see below) and prints any sanitizer report. |
| `savetest.py` | Save and restore round trip: play, save with `S`, restart, compare the status line.  Needs pyte (`.venv/bin/python tools/savetest.py ./hack SEED`, with `data/moves` copied to `run/moves`); prints MATCH, MISMATCH or SKIP (the character died first). |

Sanitizer build with the test hooks: `make OBJDIR=obj_tasan BIN=hack_tasan CFLAGS="-std=c99 -O1 -g -DHACK_TESTHOOKS -fsanitize=address,undefined" hack_tasan`.

## Maintenance scripts

`gen_save_scalars.py` regenerates `src/save_scalars.h` (the list of globals written to a save file) from the externs in
`hack.h`; run it after adding, removing or renaming a global.  `rename_globals.py MAP` renames globals across the source.
`regen_analysis.sh` recreates the files extracted from `HACK.EXE` (`analysis/code.bin`, `ds.bin`, `ds_image.c`,
`ds_strings.txt`, `decomp.c`, `functions2.txt`) from your own copy of the EXE; the Ghidra half uses the scripts in `ghidra/`
(see [`analysis/README.md`](../analysis/README.md)).  `match.py` is a leftover from the first analysis pass.
`first-pass/` is retired, see its README: do not run it.

The version command also prints the reconstruction's name and tag, which the EXE does not; `hack_test` leaves that out, so its `^V` line is the EXE's.
