# HACK.EXE reconstruction: status and plan

Goal: portable C99 source (Linux, BSD, macOS) that plays like `HACK.EXE`, Jay Fenlason's DOS port of Hack
(Lattice C 2.1, 16-bit small model).

## Status

The whole program is reconstructed (all 291 functions of the EXE except the Lattice runtime and the BIOS
screen calls, which `src/port.c` replaces).  `make` builds `./hack`; it is clean under `clang -std=c99 -Wall
-Wextra -fno-common` and the sanitizer builds.  Screens and random-number streams match HACK.EXE for every
recorded test session (14 sessions, dungeon levels 1 to 14); see `analysis/NOTES_integration.md`.

Not yet done:
- Behaviour that the recorded sessions do not reach (shops other than the starting shop, most wand/ring/scroll
  effects, long games).  The next step is more and smarter sessions (`tools/bot.py` explores and fights but does
  not use items on purpose) and a wider regression set.
- Save/restore is only tested by a round trip of the status line (`tools/savetest.py`), not against the EXE (whose
  save files are dumps of its 16-bit data segment).
- Remaining `/* GUESS */` names for flag bits and a few globals (grep the source).
- Build and test on Linux (only macOS has been used).
- Save files use a portable format and are not compatible with the DOS program.
- Licensing: the repository is CC BY-NC-SA 4.0 (`LICENSE`).  Still to decide: whether the data extracted from the EXE
  in `analysis/` may be published (see "Provenance" below).

## Layout
- `src/`        the game: `hack.cmd.c` (commands), `hack.obj.c` (objects, rays, throwing), `hack.misc.c` (level files,
                death/score, options, hunger, start-of-game shop), `hack.lev.c` (level generation, `main`, main loop),
                `hack.mon.c` and `hack.mattk.c` (monsters and their attacks), `hack.move.c` (movement, traps, `rhack`),
                `hack.inv.c` (inventory, `getobj`, glyph drawing), `hack.pri.c` (status line, messages, shops),
                `hack.save.c` (portable save/restore), `port.c` (terminal, files, clock), `globals.c`, `hack.h` (shared
                types, constants and globals), `hack.X.h` (one per `.c`: its functions and private constants), `port.h`,
                `config.h`
- `data/`       help text and `moves` (copied next to the game when it runs)
- `analysis/`   Ghidra output (`decomp.c`, `functions2.txt`), name tables from the first analysis pass (`names.tsv`,
                `funcs.tsv`, `globals.tsv`: they still use the placeholder names), per-module notes (`NOTES_*.md`)
- `tools/`      analysis scripts (`ghidra/`, `match.py`), the emulator and comparison tools (see `tools/README.md`),
                recorded test sessions (`sessions/`)
- `run/`        scratch output of the tools (git-ignored)

## Facts established
- Code segment 1000, data segment 1f84; strings at DS:0000-34c0, globals 34c0-5090.
- Lattice frame: `push bp; sub sp,N; mov bp,sp`.  The Lattice library is only about 2.5 KB at the end of the code.
- Library helpers: f616 `rn2` (a 16-bit LFSR, bit-exact in `port.c`), f639 `rnd`, f640 `rn1`, f64c `d`, f609 clock seed,
  f6e3 `getenv`, f3e0 `strchr`, f34e wait for space; db10 is `pline` (the message routine).
- Main is f76f6 (`main_loop`).  Timer table at DS:4780, 20 slots of {when, fn, arg, msg, flagp}.
- Only int 21h and int 10h are used by the program, which is what makes the headless emulator possible.
- Cell types, flag bits and the monster/object/redraw flags are defined once in `hack.h`; ring-effect slots at
  DS:48a6.. follow the EXE's ring table.

## Testing and verification
- `make testbin` builds `./hack_test` (test hooks: `HACK_DOSTIME`, `HACK_GODHP`, `HACK_DIVE`, RNG/monster logs).
- `tools/regress.py [--quick] [--refresh]`: replays the sessions in `tools/sessions/` and compares every screen with
  HACK.EXE's.  Needs the `.venv` (Unicorn, pyte): see `tools/README.md`.
- `tools/stepcmp.py`, `rngcmp.py`, `botcmp.sh`: find the first differing screen or random-number call for any key
  sequence; `make asan` / `tools/asanreplay.py`: sanitizer runs.
- `analysis/NOTES_integration.md` lists the deliberate deviations from the EXE and the defects found so far.

## Rules
- Behaviour identical to the EXE unless a deviation is listed in `NOTES_integration.md`.
- Header discipline as in the README ("Source conventions"): definitions in headers, file-local things `static`,
  each `.c` includes only the headers it uses.
- One fix per commit; run `make testbin && tools/regress.py` before committing (`--quick` for small changes).
- Mark guesses with `/* GUESS */`; record confirmed facts in the notes.

## Provenance
Reconstructed from the decompilation of the supplied `HACK.EXE`.  The 1982 source recovered by others
(github.com/Critlist/protoHack, github.com/Critlist/fenlason-hack and the upstream github.com/Sustainable-Games/fenlason-hack;
CC BY-NC-SA 4.0) was used only for vocabulary.  Full references are in the README.  `analysis/` contains images and a
decompilation of the EXE; check the licensing of the original program before publishing them.
