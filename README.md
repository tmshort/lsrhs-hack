# HACK.EXE reconstruction

C source recreated from Jay Fenlason's DOS port of Hack (`HACK.EXE`, built with Lattice C 2.1, 16-bit small model)
by decompiling the binary and rewriting it as readable, portable C99.  The goal is a game that behaves exactly like
the original.

**Status:** complete and checked against the original program on a set of recorded games (see "How it was checked").
Developed and tested on macOS only; it uses nothing but the C library and a POSIX terminal, so Linux and BSD should work,
but that has not been tried yet.

## Building and playing

    make            # builds ./hack  (needs a C99 compiler; no curses, it drives the terminal with ANSI escapes)
    make play       # runs it in ./play, a scratch directory holding a copy of data/
    HACKDIR=/some/dir ./hack      # score, save and level files live in $HACKDIR (default: the current directory)

The terminal must be at least 80x25.  Options come from the `HACK` environment variable, written as in the DOS
`hack.bat`:

    HACK="name Todd,takeask,passgo,istring bruvxxxAAA" ./hack

(`name <your name>`, `passgo`, `clear`, `take`, `takeask`, `list`, `keys <file>`, `istring <canned input>`.)  The game draws with IBM PC
(CP437) characters; `HACK_CHARSET=utf8|ascii|cp437` chooses how they are shown (default: UTF-8 if the locale is
UTF-8, otherwise plain ASCII).  `S` saves and quits; running the game again restores.

## How it was checked

The original `HACK.EXE` can be run headless in an x86 emulator (it uses only two DOS interrupts), with a fixed clock and
scripted keystrokes.  The same keystrokes and clock drive this reconstruction, and the 80x25 screen after every key and
every call of the random number generator are compared.  Fourteen recorded sessions (about 10,000 screens, including
bot-driven dives to dungeon level 14) are identical.  Comparing them found and fixed a number of bugs; see
`analysis/NOTES_integration.md`.  To repeat it: `tools/README.md` (it needs your own copy of `HACK.EXE`, which is not part
of this repository).

## Differences from the original

- Save files use a portable format; they cannot be exchanged with the DOS program.
- The original crashes with a divide error when you step on a falling-boulder trap with armor class 0 to 3; this
  version does not.  (A deliberate fix, documented in the code.)
- Memory-safety fixes where the original read or wrote outside its buffers; the terminal replaces the BIOS screen, so the
  cursor is left on the bottom line when the game ends.

The full list is in `analysis/NOTES_integration.md`.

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
- The Makefile builds with `-Wmissing-prototypes -Wmissing-variable-declarations -Wstrict-prototypes
  -Wold-style-definition -fno-common`, so a violation of the last rule shows up as a warning.

## Layout

`src/` the game, `data/` help text, `analysis/` decompiler output and notes, `tools/` analysis, test and comparison tools,
`PLAN.md` status and remaining work.  Tests that need no copy of the original: `make asan`, `make fuzz`, `make levtest`.

## Provenance

Written from the decompilation of the supplied `HACK.EXE`.  The 1982 source of Fenlason's original Hack, recovered by others
(github.com/Critlist/protoHack and github.com/Critlist/fenlason-hack, CC-BY-NC-SA 4.0), was used for vocabulary only; the EXE
is a much later and much larger program.  Hack was written by Jay Fenlason with Kenny Woodland, Mike Thome and Jon Payne.
`analysis/` contains data extracted from the EXE and a decompilation of it; check the licensing of the original before
publishing them.
