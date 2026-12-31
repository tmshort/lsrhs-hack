# Developing LSRHS Hack

This is for people working on the code.  To build and play, see the [README](README.md).

## Requirements

Building and playing need only a C99 compiler and `make` (see the [README](README.md#requirements)).  For the rest:
- Python 3 with the `unicorn` and `pyte` packages and your own copy of `HACK.EXE`, for the comparison with the original
  ([`tools/README.md`](tools/README.md));
- clang for `make analyze` and `make coverage` (with `llvm-cov` and `llvm-profdata`); `make warn` works with clang or GCC;
- `make testbin`, which builds the game with the test hooks, uses `execinfo.h` (glibc or macOS; not musl);
- Ghidra and a JDK to regenerate the analysis files ([`analysis/README.md`](analysis/README.md)).

## Build variants

    make warn       # compiles everything with (almost) every warning enabled, as errors (clang's -Weverything, or GCC's set)
    make analyze    # clang's static analyzer (five known, harmless dead-store reports)
    make testbin    # ./hack_test: the game with the test hooks, for the comparison with HACK.EXE
    make asan       # ./hack_asan: AddressSanitizer and UBSan
    make fuzz       # ./hack_fuzz: sanitizers and test hooks, started deep and with many hit points
    make levtest timertest objtest attacktest    # the unit tests
    make coverage   # coverage of the recorded and random sessions (needs HACK.EXE)


## Tests, CI and releases

    make check          # unit tests (levtest, timertest, objtest, attacktest) and random-key runs on the sanitizer build
    make check-save     # save and restore round trip (python3 with `pip install pyte`; use PYTHON=.venv/bin/python for the venv)

`.github/workflows/ci.yml` runs `make`, `make warn`, `make check` and `make check-save` on Linux (GCC and clang) and macOS, and a CMake
build, for every push to `main` and every pull request.  None of it needs `HACK.EXE`; the comparison with the original
(`tools/regress.py`, `tools/itemfuzz.py`) runs only where the EXE is.  Pushing a tag that starts with `v` runs
`.github/workflows/release.yml`: it builds and tests on Linux and macOS, packs the game with its data files (`tools/package.sh`),
and publishes a GitHub release with those archives and their SHA-256 sums.  To release:

    git tag -a v0.2.0 -m "Release 0.2.0" && git push origin main v0.2.0

An unpacked archive runs from its own directory (`./hack`), or with `HACKDIR` set to that directory.

## How it was checked

The original `HACK.EXE` can be run headless in an x86 emulator (it uses only two DOS interrupts), with a fixed clock and
scripted keystrokes.  The same keystrokes and clock drive this reconstruction, and the 80x25 screen after every key and
every call of the random number generator are compared (and, since the EXE draws the map in colour, the colour of every cell).  Twenty recorded sessions (about 10,500 screens, including
bot-driven dives to dungeon level 14) are identical, apart from one row of the help text that was deliberately realigned.  They
exercise about 70% of the functions and 52% of the lines (about 78% and 60% with random sessions added), so some areas are checked only by the other tests (see [`PLAN.md`](PLAN.md)).  Comparing them found and fixed a number of bugs; see
[`analysis/NOTES_integration.md`](analysis/NOTES_integration.md).  To repeat it: [`tools/README.md`](tools/README.md) (it needs your own copy of `HACK.EXE`, which is not part
of this repository).

## Test-build environment variables

These exist only in the test builds (`hack_test` from `make testbin`, `hack_fuzz` from `make fuzz`).  The variables of the normal game are
in the [README](README.md#environment-variables).

| Variable | Meaning |
|---|---|
| `HACK_DOSTIME=H:M:S.C` | *`hack_test`* (`make testbin`).  A fixed "DOS clock", which seeds the random numbers, so a run can be compared with `HACK.EXE`. |
| `HACK_GODHP=N` | *`hack_test`*.  Set hit points and maximum to N at every key request. |
| `HACK_DIVE=N` | *`hack_test`*.  At every Nth key request (after the first 20) put the hero on the down stairs, if the level has any. |
| `HACK_RNGLOG=file` | *`hack_test`*.  Write every call of the random number generator, and a `KEY n` line at each key request, to the file. |
| `HACK_RNGBT=n` | *`hack_test`*, with `HACK_RNGLOG`.  Also write a backtrace into the log at the n-th random number call (0 is the first), to find who made it. |
| `HACK_MONLOG=file` | *`hack_test`*.  At each key request write one line listing the monsters (position, letter, state bytes, hit points). |
| `HACK_CRLOG=file` | *`hack_test`*.  Write the room-creation attempts of the level generator (the rectangle and the map of cell types). |
| `HACK_STATELOG=file` | *`hack_test`*.  At each key request write one line with the scalar globals whose address in the EXE is known (`tools/state_vars.json`); `tools/statecmp.py` compares it with the same dump of HACK.EXE. |
| `HACK_LEVLLOG=file`, `HACK_OBJLOG=file` | *`hack_test`*.  At each key request write the whole map (hex of `scrsym`,`flags` for every cell) or the floor object list; `dosrun.py --levllog/--objlog` writes the same for the EXE and `tools/levldiff.py` shows the differing cells. The state log's `levl=`, `mons=` and `objs=` fields are checksums of the same data. |
| `HACK_FXLOG=file` | *`hack_test`*.  Append a line for every monster hook (`H`) and attack effect (`E`) that runs, with the function's offset (`nm` gives the names); `make attacktest` uses it. |
| `HACK_FUZZ_LEVEL=N`, `HACK_FUZZ_HP=N` | *`hack_fuzz`* (`make fuzz`).  Start on dungeon level N, and with N hit points. |

## Source conventions

Each source file `hack.X.c` has a header `hack.X.h`; the headers and what goes where:

- `hack.h` holds what several files share: the types (`struct obj`, `struct monst`, ...), constants and flag bits, the
  global variables (declared `extern`), and a few generic helpers.  It does not include the other headers.
- `hack.X.h` declares the functions of `hack.X.c` that other files call, plus the constants and types private to
  that file (they live in a header, not in the `.c`).  Every header includes `hack.h` itself.
- `port.h` is the platform layer (terminal, files, clock); `config.h` the feature-test macros, which `port.c`
  includes before anything else; `save_scalars.h` is generated (`tools/gen_save_scalars.py`).
- A `.c` file includes `hack.h`, its own header, and exactly the other `hack.Y.h` headers it uses.  It contains
  no `#define`, `struct`, `enum` or `typedef` at file scope, no `extern` declarations, and no function or variable
  that is not either declared in a header or `static`.  A file-local function or variable is `static`; a
  `static` function used before its definition gets a forward declaration at the top of the `.c`.
- Every source file starts with the license identifier, the reconstruction copyright, the attribution to Hack's authors and the CWI page that has Fenlason's notice
  (see [License](README.md#license) and [Credits](README.md#credits)); a new file gets the same three lines.  `src/save_scalars.h` is generated, so the notice is written
  by `tools/gen_save_scalars.py`.
- The Makefile builds with `-Wmissing-prototypes -Wmissing-variable-declarations -Wstrict-prototypes
  -Wold-style-definition -fno-common`, so a violation of the last rule shows up as a warning.

## Layout

`src/` the game, `data/` help text (`moves` is UTF-8; the game also reads the original CP437 `MOVES`) and the manual, `analysis/` notes and name tables (see [`analysis/README.md`](analysis/README.md)), `tools/` analysis, test and comparison tools (see [`tools/README.md`](tools/README.md)),
`.github/workflows/` CI and release, [`PLAN.md`](PLAN.md) status and remaining work.

## Provenance and references

This reconstruction was written from the decompilation of `HACK.EXE`, the DOS port.  The recovered 1982 source of Jay Fenlason's
original Hack (below) was consulted only for vocabulary, that is for names and the general structure of the program (for
example `struct monst` and the names in `hack.vars`); the game logic and the data tables were taken from the EXE, which is a
much later and much larger program than that source.  `analysis/` holds the notes and name tables; the data extracted from
the EXE (its code and data segments and the Ghidra decompilation) is not in the repository, and
`tools/regen_analysis.sh` recreates it from your own copy of `HACK.EXE`.

Sources read:
- https://github.com/Critlist/protoHack: the original 1981-82 Hack restored to run on modern systems.  Its README gives the
  history: Fenlason's source was long thought lost, and was found in Brian Harvey's preserved backups of the school's PDP-11
  and published by Dan Stormont.
- https://github.com/Critlist/fenlason-hack: the original source tree, as submitted for the USENIX 1982-1 tape
  (K&R C for a PDP-11 running BSD UNIX; its README says CC BY-NC-SA 4.0, but see [License](README.md#license)).
- https://github.com/Sustainable-Games/fenlason-hack: where protoHack's README says Dan Stormont published the original
  working tree; https://github.com/Sustainable-Games/snaphack is the Snap!Hack project it was recovered for.

Background that was read for the license question only:
- https://homepages.cwi.nl/~aeb/games/hack/hack.html (Andries Brouwer's Hack page): Fenlason's 1982 BSD notice and CWI's 1985 one
- https://nethackwiki.com/wiki/HACK (Jay Fenlason's Hack): says the DOS port, Hack 1.21, has no named porter and no known source
- https://linux.com/news/train-life-nethacks-papa (an interview with Fenlason): no license terms
