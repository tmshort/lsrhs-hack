# LSRHS Hack

Hack is a text-mode dungeon-crawling game in the style of Rogue: you explore randomly generated levels, fight monsters, collect
gold and magic items, and try to go deeper without dying.  Jay Fenlason wrote it in 1981-82 as a student at Lincoln-Sudbury
Regional High School (LSRHS), and it went on to become the ancestor of NetHack.

tmshort played Hack on the LSRHS PDP-11/70 and VAX-11/780 Unix machines, and wanted to play it again on modern hardware.  The
original `HACK.EXE`, a 16-bit DOS port of Fenlason's Hack (built with Lattice C 2.1) that calls itself Hack 1.21, can still be played
in DOSBox, but its source is not available, and the only source found was the original 1982 version, which does not match what the
game had evolved into by the mid 1980s.

So this is a reconstruction of `HACK.EXE`, not a port of the 1982 source: the binary was decompiled and rewritten as readable,
portable C99, with the help of Claude, and then checked against the original by running both on the same keystrokes and comparing
every screen.  The goal is a reasonably faithful reproduction of Hack 1.21: the same
screens, messages and random-number behaviour.  As a faithful reproduction, the intent is to not add new features, but to only fix
reconstruction bugs: a difference from `HACK.EXE` is a bug, and the fix is to match the EXE.  The few differences that are deliberate
are listed in [`analysis/NOTES_integration.md`](analysis/NOTES_integration.md) (for example, the port does not reproduce the EXE's
divide-by-zero crash).

The reconstruction has its own release numbers, which are the git tags of this repository.  The `version` command (`^V`) prints the
original's line and then the reconstruction and its latest tag, for example
`Hack version 1.21 (Slak was here!)  hamilton's reconstruction v0.1.0`.  ("hamilton" was tmshort's user name at the time.)
A build outside a git checkout, or before the first tag, shows a commit id or `unknown` instead of a tag.

**Status:** complete.  It plays like `HACK.EXE`, and it has been checked against the original screen by screen, with the same
keystrokes and clock (how: [DEVELOPING.md](DEVELOPING.md#how-it-was-checked)).  It is developed on macOS (Apple clang) and builds
without warnings on Linux with GCC; BSD has not been tried.  It uses nothing but the C library and a POSIX terminal.

## Download

Prebuilt archives for Linux (x86_64) and macOS (arm64) are on the
[Releases page](https://github.com/tmshort/lsrhs-hack/releases), each with a SHA-256 file.  Unpack one, `cd` into the directory
and run `./hack`.  The archive holds the game, its data files, this README and the license; it does not include `HACK.EXE`.

## Requirements

To build and play:
- a C99 compiler (Apple clang, clang or GCC);
- GNU make (`make` on macOS and Linux; `gmake` on the BSDs), or CMake 3.10 or later;
- a POSIX system with `termios` and the C library; there is no curses or other library, and nothing to install on macOS (Xcode
  command line tools: `xcode-select --install`) or on Linux (Debian and Ubuntu: `sudo apt install build-essential`;
  Fedora: `sudo dnf install gcc make`);
- a terminal of at least 80x25 that understands ANSI escape sequences; a UTF-8 terminal and locale for the box-drawing look,
  otherwise the game falls back to ASCII (see `HACK_CHARSET` below);
- git is optional: the `version` command shows the latest git tag, or `unknown` when the source is not a git checkout.

## Building and playing

    make            # builds ./hack
    make play       # runs it in ./play, a scratch directory holding a copy of data/
    HACKDIR=/some/dir ./hack      # score, save and level files live in $HACKDIR (default: the current directory); the help text is looked up there first, then in the source tree's `data/`

The terminal must be at least 80x25.  Options come from the `HACK` environment variable, written as in the DOS
`hack.bat`:

    HACK="name Todd,takeask,passgo,istring bruvxxxAAA" ./hack

(`name <your name>`, `passgo`, `clear`, `take`, `takeask`, `list`, `keys <file>`, `istring <canned input>`.)  The game draws with IBM PC
(CP437) characters; `HACK_CHARSET=utf8|ascii|cp437` chooses how they are shown (see [Environment variables](#environment-variables)).
`S` saves and quits; running the game again restores.  `?` shows the in-game help, and the manual
[`data/HACKINFO.TXT`](data/HACKINFO.TXT) lists the monsters, items, commands and options.

A save or level file from another version of the program is refused with a message (a save starts a new game; a level file stops the
game and tells you which files to remove).

## Environment variables

| Variable | Meaning |
|---|---|
| `HACK` | The options string (`name`, `passgo`, `clear`, `take`, `takeask`, `list`, `keys <file>`, `istring <canned input>`), as in the DOS `hack.bat`. |
| `HACKDIR` | The directory for `hack.sav`, `level.N` and the score file `hack.lst`.  Default: the current directory.  The help text `moves` is looked up there first (so the original DOS `MOVES` file works too), then in the source tree's `data/`; that path is fixed when you build, so move the tree and you must rebuild. |
| `HACK_CHARSET` | How the map characters are written to the terminal.  The game draws with IBM PC code page 437 bytes (the walls, the floor shade, the doors, the hero's smiley); plain ASCII `0x20`..`0x7e` is always written as is.  `cp437`: the raw bytes, for a terminal that is in CP437 mode.  `utf8`: the matching Unicode characters (box drawing, shades, the smiley).  `ascii`: a plain ASCII look-alike for each (the hero is `@`, the walls `\|` and `-`, the floor `.`, a door `+`, a corridor or doorless doorway `#`).  Any other non-empty value means `ascii`.  If it is unset the locale decides: the first of `LC_ALL`, `LC_CTYPE` and `LANG` that is set, and `utf8` if it mentions UTF-8, otherwise `ascii`.  It only changes the output; the keys you type are not affected. |
| `HACK_COLOR` | Colour for the map, as on a colour display with the original: walls green, doors light blue, the hero orange-brown (CGA brown; drawn with 256-colour 130 because ANSI's brown is a dim yellow), the stairs light blue and cyan, objects and monsters by their letter (the EXE derives each attribute from the character).  Text stays in the terminal's own colour.  On by default when the output is a terminal (off for a pipe, with `NO_COLOR` set, or for `TERM=dumb`); `HACK_COLOR=0` turns it off and `HACK_COLOR=1` forces it on. |
| `HACK_CURSOR` | The DOS cursor is a blinking underscore; a terminal's block cursor would sit on top of the hero.  The game sets an underscore cursor (the DECSCUSR sequence, which xterm, iTerm2, macOS Terminal, GNOME Terminal, kitty and Windows Terminal understand; others ignore it) when the output is a terminal, and puts the terminal's own shape back on exit or in a shell.  `HACK_CURSOR=0` leaves the cursor alone. |
| `LC_ALL`, `LC_CTYPE`, `LANG` | Read only to choose the default for `HACK_CHARSET`, in that order. |
| `SHELL` | The shell the `!` command starts (default `/bin/sh`). |

Variables that exist only in the test builds are listed in [DEVELOPING.md](DEVELOPING.md#test-build-environment-variables).

## Differences from the original

- Save files use a portable format; they cannot be exchanged with the DOS program.
- Spelling mistakes of the DOS program are fixed: "resurrection", "It's cursed", "whizzes", "kryptonite", "onyx", "berserking", and a
  few typos in the help screen.
- The original crashes with a divide error when you step on a falling-boulder trap with armor class 0 to 3; this
  version does not.  (A deliberate fix, documented in the code.)
- Memory-safety fixes where the original read or wrote outside its buffers; the terminal replaces the BIOS screen, so the
  cursor is left on the bottom line when the game ends.

The full list is in [`analysis/NOTES_integration.md`](analysis/NOTES_integration.md).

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
was preserved by Brian Harvey and published by Dan Stormont (see [Provenance and references](#provenance-and-references)).  Hack was later rewritten by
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

## For developers

[`DEVELOPING.md`](DEVELOPING.md) covers building with the tests, how the reconstruction was checked against `HACK.EXE`, the
source conventions, CI and releases.  [`PLAN.md`](PLAN.md) is the status and what remains, [`tools/README.md`](tools/README.md) describes the tools, and
[`analysis/README.md`](analysis/README.md) the notes and name tables.
