# LSRHS Hack

C source recreated from the DOS port of Jay Fenlason's Hack (`HACK.EXE`, built with Lattice C 2.1, 16-bit small model)
by decompiling the binary and rewriting it as readable, portable C99.  The goal is a reasonably faithful reproduction of
Hack 1.21, the version this DOS port calls itself: the same screens, messages and random-number behaviour.  It is a
reconstruction with its own release numbers, which are the git tags of this repository.  The `version` command (`^V`)
prints the original's line and then the reconstruction and its latest tag, for example
`Hack version 1.21 (Slak was here!)  hamilton's reconstruction v0.1.0`.  ("hamilton" was tmshort's user name at the time.)
A build outside a git checkout, or before the first tag, shows a commit id or `unknown` instead of a tag.

As a faithful reproduction, the intent is to not add new features, but to only fix reconstruction bugs: a difference from
`HACK.EXE` is a bug, and the fix is to match the EXE.  The few differences that are deliberate are listed in
[`analysis/NOTES_integration.md`](analysis/NOTES_integration.md) (for example, the port does not reproduce the EXE's divide-by-zero crash).

tmshort wanted to recreate the game he played on LSRHS (Lincoln-Sudbury Regional High School) PDP-11/70 and VAX-11/780 Unix machines,
on modern hardware.  The original HACK.EXE can still be played via DOSBox.  The only source tmshort was able to find was the
original 1982 version, which does not match what the game had evolved into by the mid 1980s.

**Status:** complete and checked against the original program on a set of recorded games (see [How it was checked](#how-it-was-checked)).
Developed and tested on macOS (Apple clang), where the comparison with `HACK.EXE` runs (the characters and their colours).  It uses nothing but the C library and a
POSIX terminal.  On Linux with GCC, `make` and `make warn` build without warnings (checked by the author); the comparison tests
have only been run on macOS, and BSD has not been tried.

## Requirements

To build and play:
- a C99 compiler (Apple clang, clang or GCC);
- GNU make (`make` on macOS and Linux; `gmake` on the BSDs), or CMake 3.10 or later: the `CMakeLists.txt` builds just the game;
- a POSIX system with `termios` and the C library; there is no curses or other library, and nothing to install on macOS (Xcode
  command line tools: `xcode-select --install`) or on Linux (Debian and Ubuntu: `sudo apt install build-essential`;
  Fedora: `sudo dnf install gcc make`);
- a terminal of at least 80x25 that understands ANSI escape sequences; a UTF-8 terminal and locale for the box-drawing look; otherwise the game falls back to ASCII (see `HACK_CHARSET`);
- git is optional: the `version` command shows the latest git tag, or `unknown` when the source is not a git checkout.

Only for the optional checks (see [`tools/README.md`](tools/README.md)): Python 3 with the `unicorn` and `pyte` packages, your own copy of `HACK.EXE`,
and, for `make analyze` and `make coverage`, clang (`make warn` works with clang or GCC).  `make testbin`, which builds
the game with the test hooks, uses `execinfo.h` (glibc or macOS; not musl).  Regenerating the analysis files needs Ghidra and a
JDK ([`analysis/README.md`](analysis/README.md)).

## Building and playing

    make            # builds ./hack  (needs a C99 compiler; no curses, it drives the terminal with ANSI escapes)
    make play       # runs it in ./play, a scratch directory holding a copy of data/
    make warn       # compiles everything with (almost) every warning enabled, as errors; `make analyze` runs clang's static analyzer
    HACKDIR=/some/dir ./hack      # score, save and level files live in $HACKDIR (default: the current directory); the help text is looked up there first, then in the source tree's `data/`

The terminal must be at least 80x25.  Options come from the `HACK` environment variable, written as in the DOS
`hack.bat`:

    HACK="name Todd,takeask,passgo,istring bruvxxxAAA" ./hack

(`name <your name>`, `passgo`, `clear`, `take`, `takeask`, `list`, `keys <file>`, `istring <canned input>`.)  The game draws with IBM PC
(CP437) characters; `HACK_CHARSET=utf8|ascii|cp437` chooses how they are shown (see [Environment variables](#environment-variables)).  `S` saves and quits;
running the game again restores.

### Tests without `HACK.EXE`, CI and releases

    make check          # unit tests (levtest, timertest, objtest, attacktest) and random-key runs on the sanitizer build
    make check-save     # save and restore round trip (python3 with `pip install pyte`; use PYTHON=.venv/bin/python for the venv)

`.github/workflows/ci.yml` runs `make`, `make warn`, `make check` and `make check-save` on Linux (GCC and clang) and macOS, and a CMake
build, for every push to `main` and every pull request.  None of it needs `HACK.EXE`; the comparison with the original
(`tools/regress.py`, `tools/itemfuzz.py`) runs only where the EXE is.  Pushing a tag that starts with `v` runs
`.github/workflows/release.yml`: it builds and tests on Linux and macOS, packs the game with its data files (`tools/package.sh`),
and publishes a GitHub release with those archives and their SHA-256 sums.  To release:

    git tag -a v0.2.0 -m "Release 0.2.0" && git push origin main v0.2.0

An unpacked archive runs from its own directory (`./hack`), or with `HACKDIR` set to that directory.

### Environment variables

Every variable the program reads.  The first group works in every build; the others only exist in the test builds.

| Variable | Meaning |
|---|---|
| `HACK` | The options string (`name`, `passgo`, `clear`, `take`, `takeask`, `list`, `keys <file>`, `istring <canned input>`), as in the DOS `hack.bat`. |
| `HACKDIR` | The directory for `hack.sav`, `level.N` and the score file `hack.lst`.  Default: the current directory.  The help text `moves` is looked up there first (so the original DOS `MOVES` file works too), then in the source tree's `data/`; that path is fixed when you build, so move the tree and you must rebuild. |
| `HACK_CHARSET` | How the map characters are written to the terminal.  The game draws with IBM PC code page 437 bytes (the walls, the floor shade, the doors, the hero's smiley); plain ASCII `0x20`..`0x7e` is always written as is.  `cp437`: the raw bytes, for a terminal that is in CP437 mode.  `utf8`: the matching Unicode characters (box drawing, shades, the smiley).  `ascii`: a plain ASCII look-alike for each (the hero is `@`, the walls `\|` and `-`, the floor `.`, a door `+`, a corridor or doorless doorway `#`).  Any other non-empty value means `ascii`.  If it is unset the locale decides: the first of `LC_ALL`, `LC_CTYPE` and `LANG` that is set, and `utf8` if it mentions UTF-8, otherwise `ascii`.  It only changes the output; the keys you type are not affected. |
| `HACK_COLOR` | Colour for the map, as on a colour display with the original: walls green, doors light blue, the hero orange-brown (CGA brown; drawn with 256-colour 130 because ANSI's brown is a dim yellow), the stairs light blue and cyan, objects and monsters by their letter (the EXE derives each attribute from the character).  Text stays in the terminal's own colour.  On by default when the output is a terminal (off for a pipe, with `NO_COLOR` set, or for `TERM=dumb`); `HACK_COLOR=0` turns it off and `HACK_COLOR=1` forces it on. |
| `HACK_CURSOR` | The DOS cursor is a blinking underscore; a terminal's block cursor would sit on top of the hero.  The game sets an underscore cursor (the DECSCUSR sequence, which xterm, iTerm2, macOS Terminal, GNOME Terminal, kitty and Windows Terminal understand; others ignore it) when the output is a terminal, and puts the terminal's own shape back on exit or in a shell.  `HACK_CURSOR=0` leaves the cursor alone. |
| `LC_ALL`, `LC_CTYPE`, `LANG` | Read only to choose the default for `HACK_CHARSET`, in that order. |
| `SHELL` | The shell the `!` command starts (default `/bin/sh`). |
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

## How it was checked

The original `HACK.EXE` can be run headless in an x86 emulator (it uses only two DOS interrupts), with a fixed clock and
scripted keystrokes.  The same keystrokes and clock drive this reconstruction, and the 80x25 screen after every key and
every call of the random number generator are compared.  Nineteen recorded sessions (about 10,500 screens, including
bot-driven dives to dungeon level 14) are identical, apart from one row of the help text that was deliberately realigned.  They
exercise about 70% of the functions and 52% of the lines, so some areas are checked only by the other tests (see [`PLAN.md`](PLAN.md)).  Comparing them found and fixed a number of bugs; see
[`analysis/NOTES_integration.md`](analysis/NOTES_integration.md).  To repeat it: [`tools/README.md`](tools/README.md) (it needs your own copy of `HACK.EXE`, which is not part
of this repository).

## Differences from the original

- Save files use a portable format; they cannot be exchanged with the DOS program.
- The original crashes with a divide error when you step on a falling-boulder trap with armor class 0 to 3; this
  version does not.  (A deliberate fix, documented in the code.)
- Memory-safety fixes where the original read or wrote outside its buffers; the terminal replaces the BIOS screen, so the
  cursor is left on the bottom line when the game ends.

The full list is in [`analysis/NOTES_integration.md`](analysis/NOTES_integration.md).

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
  (see [License](#license) and [Credits](#credits)); a new file gets the same three lines.  `src/save_scalars.h` is generated, so the notice is written
  by `tools/gen_save_scalars.py`.
- The Makefile builds with `-Wmissing-prototypes -Wmissing-variable-declarations -Wstrict-prototypes
  -Wold-style-definition -fno-common`, so a violation of the last rule shows up as a warning.

## Layout

`src/` the game, `data/` help text (`moves` is UTF-8; the game also reads the original CP437 `MOVES`), `analysis/` notes and name tables (see [`analysis/README.md`](analysis/README.md)), `tools/` analysis, test and comparison tools,
[`PLAN.md`](PLAN.md) status and remaining work.  Tests that need no copy of the original: `make asan`, `make fuzz`, `make levtest`, `make timertest`, `make objtest`, `make attacktest`, `make coverage` (needs HACK.EXE); `make warn` compiles with (almost) every warning as an error.

## License

SPDX-License-Identifier: BSD-3-Clause

Copyright (c) 2026 Todd Short (the reconstruction).  Based on Hack, Copyright (c) 1982 Jay Fenlason, with Kenny Woodland,
Mike Thome and Jon Payne.

The source in `src/`, the tools and the documentation of this repository are under the BSD license in [`LICENSE`](LICENSE).  It is the
license that Jay Fenlason placed all the Hack code he wrote under, and [`LICENSE`](LICENSE) reproduces his notice.  His own statement of it is
on Andries Brouwer's Hack page, in the section "Hack copyright", where it is signed "Jay Fenlason":
https://homepages.cwi.nl/~aeb/games/hack/hack.html.  The same page gives CWI's separate BSD license for Hack 1.0.3 (1985); nothing
of that version is used here.

- The license covers what was written for this repository.  It grants no rights in `HACK.EXE`, whose DOS port has no
  confirmed author or terms (see the next item), and the same goes for anything you extract from the EXE with
  `tools/regen_analysis.sh`.
- On who made the DOS port (`HACK.EXE`), which is not established: the NetHack Wiki describes it as the 16-colour CGA DOS port "Hack 1.21", distributed as `hack121.zip` in
  binary form from Ali Harlow's website, and it prints "Slak was here!" in its version line.  The wiki suggests, with
  "apparently", that Slak is Jay Fenlason, whose Usenet signature has a "slack"-like bang path; it does not name the porter,
  and no source of it is known.  That is a hint that the port is Fenlason's own work and so under his notice, not a fact this
  repository relies on.
- `data/moves` and the help text in `data/` are the original program's files, shipped because the game needs them.
  [`data/HACKINFO.TXT`](data/HACKINFO.TXT) is by Todd Short.
- Earlier versions of this repository said CC BY-NC-SA 4.0, taken from the READMEs of the two GitHub copies of the 1982 source
  (they chose it as "the closest modern license"); Fenlason's own 1982 notice, found on the CWI page, is a BSD license, which is
  why it was changed.

## Credits

Hack was written in 1981-82 at Lincoln-Sudbury Regional High School by Jay Fenlason.  In the `READ_ME` of the
original source he says "Most of hack was written by me, with help from":
- Kenny Woodland: "general random things including the original BUZZ()" (the ray code);
- Mike Thome: "the original chamelian" (the chameleon monster);
- Jon Payne: "the original lock file kludge and the massive CURS()" (the screen and cursor handling).

He also thanks the SFSU Logo Workshop ("this entire program would not have been possible without" it), "all of our
students" (without whom he would never have seen Rogue) and Mike Clancy (without whose help he would never have got to
play it).  The original source
was preserved by Brian Harvey and published by Dan Stormont (see the references below).  Hack was later rewritten by
Andries Brouwer (Hack 1.0, CWI Amsterdam, 1984) and extended by Huisjes and de Wilde (VU Amsterdam); this reconstruction
descends from Fenlason's original program, not from those versions.

Who made the DOS port that `HACK.EXE` is has not been established: the files do not say, and the NetHack Wiki does not name the
porter (see the [License](#license) section).  [`data/HACKINFO.TXT`](data/HACKINFO.TXT), a manual for it, is by Todd Short.
The reconstruction (`src/`, `tools/`) is by Todd Short (tmshort), written with the help of Claude (Anthropic's AI model; Claude
Sonnet 5.5 running in Claude Code), which analysed the decompilation, wrote and tested the C source, and built the
emulator-based tools that check it against `HACK.EXE`.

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
  (K&R C for a PDP-11 running BSD UNIX; its README says CC BY-NC-SA 4.0, but see [License](#license)).
- https://github.com/Sustainable-Games/fenlason-hack: where protoHack's README says Dan Stormont published the original
  working tree; https://github.com/Sustainable-Games/snaphack is the Snap!Hack project it was recovered for.

Background that was read for the license question only:
- https://homepages.cwi.nl/~aeb/games/hack/hack.html (Andries Brouwer's Hack page): Fenlason's 1982 BSD notice and CWI's 1985 one
- https://nethackwiki.com/wiki/HACK (Jay Fenlason's Hack): says the DOS port, Hack 1.21, has no named porter and no known source
- https://linux.com/news/train-life-nethacks-papa (an interview with Fenlason): no license terms
