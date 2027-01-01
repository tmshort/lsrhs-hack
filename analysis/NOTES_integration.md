# Integration notes (wave 2 -> a tree that links and runs)

Status: all 9 module files + port layer + save/restore link into `./hack` with no weak stubs;
clean under `clang -std=c99 -Wall -Wextra`; no AddressSanitizer/UBSan findings in the smoke,
fuzz and level-generation tests listed at the end.

## Cross-module corrections made (facts, not deviations)
- DS:4604 is the **gold** list (6-byte nodes), DS:4608 the **floor-object** list (`struct obj`).
  hack.h now has `fgold` / `fobj` the right way round; every module's cast/alias workaround is gone.
- `monst +0x1e` is `struct obj *minvent` (the monster's carried objects); m5's side table is gone.
- `shop_room` (DS:4774, `struct room *`), `shopkeeper` (4776), `shop_door` (4778, a cell, not a pointer).
- Option flags: DS:4854 `opt_passgo`, 4856 `opt_clear`, 4858 `opt_take` (defaults: list, clear, take on).
- `struct timer.arg` is `intptr_t` (lamp timers carry an object pointer); callbacks are `timer_fn_t`.
- `m_throw(int raytype)` (EXE f88de): 0 missile, 1 fire, 2 sleep, 3 cold, 4 death, 5 lightning.
- `mhitu_roll(mlev, dmg, count)` (EXE f3d9e): third argument is a flag that bumps DS:1772; the EXE's
  dochug passes the monster-name pointer there, which only matters as "non-zero".
- The EXE's `killed()` clears `shop_room->fl` (room +0x16), not a monster field.
- The shuffled appearance tables (`potion_app_p`, ...) are *initialised* data in the EXE; the wand table has 18
  entries (the first-pass table had 12). `globals.c` now initialises all four.
- Option syntax `name Todd`, `keys file`, `istring text` (space instead of `=`, as written in hack.bat) was
  mis-parsed in m3 (compared against the bare word); fixed.
- `savelev` removed a level's room timers from the global table only if the argument looked like a DS room
  address; with room indices that never matched, so room timers leaked into other levels.  Now matched by callback.
- `monnam` prints "The "/"the " with the trailing space (strings at DS:ff0/ff5).
- Floor objects are saved with their full state (pos, class, type, flags word); the first port dropped the
  flags word (enchantment, count, cursed...).

## Deliberate deviations from HACK.EXE
1. **Save files** are a portable format (32-bit LE fields, `hack.sav` + `level.N`), not a dump of the 16-bit data
   segment.  They cannot be exchanged with the DOS program.  `hack.sav` is deleted after a successful restore
   (GUESS: f5d1 looked like it unlinked it).  Not saved: "swallowed"/held state (cleared on restore), the
   fight target, top-line message history, file-static UI state.
2. **Display**: the EXE writes raw CP437 bytes to the BIOS; `port_putch` translates them (UTF-8 or ASCII fallback,
   `HACK_CHARSET`).  The terminal is driven with ANSI sequences; size assumed 80x25.
3. **File names**: `\hack.lst` -> `hack.lst` under `$HACKDIR`; lookups are case-insensitive like DOS (MOVES = moves).
4. **Memory safety** (the EXE had none): `getlin` input is limited to 118 characters (the 120-byte `linebuf`
   overran silently in DOS), `linebuf` enlarged to 512 so object descriptions cannot overflow it, `snprintf`
   throughout; `pickup`/`steal`/`getprice`/`docall`/`roomat` guard divisions and table reads that the EXE did
   on garbage (all marked GUESS in the modules); `roomat` stops at 15 rooms.
5. **Use after free** the EXE relied on.  Destroy-monsters scroll, sphere of power and genocide read `m->nmon`
   after `delmon`: fixed by saving `next` first.  A monster that kills itself with its own ray keeps acting for
   the rest of its turn in the EXE ("The xerp misses"): `delmon` now keeps the record alive in a short graveyard
   and frees it at the start of the next monster pass, which reproduces the EXE without touching freed memory.
6. **Sizes**: structs are natural C structs (not the EXE's packed 16-bit layouts); allocations use `sizeof`.
   Positions are indices into `levl[]` (`pos_t`), not DS addresses.
7. **Function-pointer tables** (commands, timers, monster hooks and effects) hold one exact type each, so no call goes
   through a cast: commands are `int f(struct obj *)` (NULL when the command takes no object), timers `void f(intptr_t)`,
   monster hooks and attack effects `int f(int)`. The EXE called handlers with the wrong number of arguments, which its
   calling convention allowed; four command handlers that returned nothing now return 0.
8. The 16-bit LFSR `rn2` is bit-exact with the EXE; the seed comes from the host clock instead of the DOS clock.
9. `done()` compares its cause string with `strcmp` (the EXE compared string addresses).
10. **`rn2(0)` does not crash** (the EXE dies with a DOS divide error, e.g. in the falling-boulder trap with armor
    class 0..3); `rn2(n)` with negative n divides by 65536+n like the EXE.  Kept on purpose, see below.
11. Out-of-range reads of the map array are bounds-checked (`cell_fl`, `cell_typ`), except the one place where the
    EXE's behaviour is visible in play (`cell_typ_exe`, used by `create_room`).
12. **Monster attack lists are typed arrays, not the EXE's word table.**  The EXE keeps one table of 152 words (`attk_tab`,
    DS:1fa4): packed attack words (dice, sides, flags), the code offset of an effect function after a word flagged
    `AT_EFFECT_*`, and the code offset of a monster's special function in the word before its list; a template points
    into it by DS address.  Here each template has `attacks` (an array of `struct attack`) and `hook` (a function pointer),
    defined at the end of hack.mattk.c.  The conversion was done by a script and checked by running the old and new
    attack loops over every hit/miss pattern for all 59 templates.  An entry flagged `AT_MORE_IF_HIT` goes on into the
    words after it (a conditional tail: the jaguar's third attack leads to two more), so those entries belong to the list.
    The bat's hook word is the room-timer offset 0xb492, but its mflags have no hook bit, so it is never called and is NULL here.
13. **A monster that hits you more than 8 times in one turn** (deep levels, many attacks): the EXE looks the count up in a
    table of the words three to eight (DS:1796) and, past its end, takes the bytes that follow as a string pointer and prints
    whatever is there.  The reconstruction prints the number ("hits 9 times!").  Found by `make check` (the sanitizer build).
14. **"ressurection" is spelled "resurrection".**  The EXE's scroll name table (DS:2d84) has the typo "ressurection", so the scroll of
    resurrection shows as "scroll of ressurection" in the EXE.  It is treated as a bug and fixed in the name table, the tests and the comments.
    The only screens that show the name are the discoveries list and a called or identified scroll.
15. **Other spelling mistakes of the EXE are fixed** (like "resurrection", item 14): in the game, "Its cursed!" is "It's cursed!",
    "wizzes" is "whizzes", "frozen by the evil eyes gaze" has its apostrophe, the key "kriptonite" is "kryptonite", the ring
    appearance "black onix" is "black onyx" and the ring "berzerking" is "berserking"; in the help file `data/moves`, "Veiw", "weild",
    "weilded", "hungary", "COMMMAND" and "automaticaly" are spelled correctly, "pay fred" is "pay the shopkeeper" and "!" is listed
    as the shell command, not redraw.  The regression's `help` session ignores the changed rows (`ignore=` takes several markers); the
    `helporig` session still matches the EXE's own help file exactly.
16. **Crashes, hangs and dangling pointers of the EXE that are fixed.**  DOS memory forgave most of them.  `make crashtest` has a case for each.
    - Every monster is freed when you change levels, and one can be removed without being killed by you (destroy monsters, genocide, an
      explosion).  The EXE then keeps `u_stuck` (the monster holding you) or `shopkeeper` pointing at it; here they are cleared, so you are free.
    - Armor that a robber steals while you put it on or take it off stays stolen; a thrown, dropped or shot object that merges into a stack is
      not read after that.  An unpaid item that is stolen and picked up again stays on the bill.
    - A monster fleeing in the maze (no rooms) and a guard toughened to 18 hit dice are divide errors in the EXE; a faker created in the maze
      when a monster stands on every gold pile recurses for ever.
    - Typed counts stop growing at about 32760 (16-bit wrap in the EXE), the shop's input line is limited, a full timer table is not overrun.
    - Map reads west of x = 0 (reachable by digging) find stone.

## Known gaps and open questions
- **Verified against HACK.EXE** (see "Verification" below): screens and random-number streams match for every
  recorded session, to dungeon level 14.  Not covered: shops beyond the starting shop, wand/ring/scroll use
  beyond what random keys reach, long games, and anything that needs a real clock or keyboard timing.
- Several flag-bit and global names are still guesses (`GUESS` in the comments, details in NOTES_m*.md).
- Library routines replaced by libc/port (not reconstructed): Lattice startup, stdio, long arithmetic.
- `shell` ('!') runs `$SHELL`; DOS ran COMMAND.COM.
- Save and restore are checked only by `tools/savetest.py` (play, save, restore, compare the status line), not against
  the EXE.  That test used to fail about one run in four; the cause was in the test, not in the save code: `bot()`
  redraws only the status fields that changed, so the last complete status line in the output was often stale.  It now
  reads the rendered screen (24 runs: 21 match, 3 skipped because the character died first, 0 failures).
- The analysis tables (`analysis/names.tsv`, `funcs.tsv`, `globals.tsv`, `decomp.c`, `functions2.txt`; `decomp.c` is
  regenerated by `tools/regen_analysis.sh`, see [`analysis/README.md`](README.md)) use the
  original placeholder names (`fn_XXXX`, `gv_XXXX`) and the EXE's addresses; they are a record of the analysis,
  not of the current source names.  Use the `EXE fXXXX` comments in `src/` to map between the two.

## Tests (all with AddressSanitizer + UBSan unless noted)
- `tools/par.sh` / `tools/smoke.py`: random movement (`move`) or every-key (`chaos`) input in a pty, 4000+ seeds-keys.
- `tools/fuzzlevels.sh` (`make fuzz`): same, starting at depth N with 900 hit points (test hooks `HACK_FUZZ_*`
  compiled in only by `make fuzz`).
- `make levtest`: 4,500 generated levels, depths 1-30 (1,470 with shops, mazes at 25).
- `tools/savetest.py`: play, save with S, restart, compare the status line.

## Findings from running the EXE headless (tools/dosrun.py) and comparing

- **Out-of-range map read (fixed, faithful):** `create_room` (f734d) checks cells x = lowx-2..hix+2, y = lowy-2..hiy+3.
  For a room at x = 77 reaching y = 23 the last cell is index 1840, one past the end of `levl[]`. In the EXE that byte is the
  high byte of `xupstair` (DS:45ff); `cell_typ()` now reproduces it (and DS:4601 for `xdnstair`), so such rooms are refused
  exactly as in the EXE and level layouts match from level 2 on.
- **Corridor goal quirk (kept):** `m_goal` (f842d) outside a room never advances its candidate list pointer, so the goal is
  always the player's position.
- **Divide error in the original (deliberately NOT reproduced):** `domove` (EXE 0xb3c1) calls `rn2(u_ac >> 2)` in the
  falling-boulder trap.  `u_ac` (DS:4878, the "Ac" on the status line) is the armor class; for AC 0..3 this is `rn2(0)` and the EXE
  dies with a DOS divide error (int 0 at f633).  The reconstruction's `rn2(0)` returns 0, so the trap hits instead of crashing.
  (An earlier version of this note wrongly said "experience level".)  Decision: keep the fix.
- Argument evaluation order: Lattice C pushes arguments right to left; clang evaluates left to right. Calls with several
  `rn2()` arguments were checked against the EXE's RNG order with `tools/rngcmp.py`.

## Verification against HACK.EXE (step 11)

Method: `tools/dosrun.py` runs the unmodified HACK.EXE headless (Unicorn x86 emulator + a small DOS/BIOS layer; only int 21h and
int 10h are used by the program).  `tools/ptyrun.py` runs `./hack_test` (built with `make testbin`) in a pty with the same keys and the
same fixed DOS clock (`HACK_DOSTIME`).  `tools/stepcmp.py` compares the 80x25 screen after every keystroke; `tools/rngcmp.py` compares every
`rn2` call (n and generator state); `tools/botcmp.sh` lets a stair-diving bot play the EXE (god-mode HP and a "dive" hook that places
the player on the down stairs every 60 keys are applied identically to both sides) and replays its keys on the new build.

Results (all with identical screens AND identical RNG streams):
- random movement/command sessions, 500 keys x many seeds and clocks: identical
- bot dives to dungeon levels 7..14, 600-1200 keys each, 8 seeds: identical until a god-mode artefact (negative experience level
  after wraith level drain) or the EXE's own crash; see below

Bugs found by the comparison and fixed in the reconstruction: shop prompt spacing, clear-to-end-of-line (ef86) not clearing, stale shadow
cursor, hunger/regeneration timers never armed, corridor goal quirk, out-of-range map read in create_room, message state not reset by the
screen redraw (ef39), crash from a monster that kills itself with its own ray (EXE use-after-free tolerated).

Known differences that remain:
- `rn2(0)`: the EXE dies with a divide error (falling-boulder trap with armor class 0..3, `rn2(u_ac >> 2)`); we continue. Kept on purpose.
- After the game ends the new build moves the cursor to the bottom line (a terminal courtesy); the EXE leaves it where it was.
- Typing more than 79 characters into a prompt line: the EXE overwrites the last column; the new build (terminal autowrap) differs.
- Sessions that push the character to a negative experience level (only reachable with the god-mode test hook) are not compared.

## Regression testing and later fixes

`tools/regress.py` replays the recorded key sessions in `tools/sessions/` (listed in `manifest.txt` with the clock and
test hooks each one used) on `./hack_test` and compares every screen with the screens HACK.EXE produced for the same keys.
The EXE's screens are generated once (by `dosrun.py`) and cached in `run/golden/`; `--refresh` regenerates them,
`--quick` runs three short sessions.  Run `make testbin` first, otherwise it tests a stale binary.  All 19 sessions
(about 10,500 screens, dungeon levels 1 to 14) match; `help` ignores the one row that was realigned on purpose, and `helporig`
runs the same keys with the original CP437 `MOVES` file and must match exactly.

Defects found and fixed while cleaning up the source (each is its own commit):
- `rn2` with a negative argument returned 0; the EXE divides by the argument as an unsigned 16-bit word.
- `objknown[]` was defined in two files; it linked only because of a lenient default.  gcc 10+ (`-fno-common`) rejects
  it.  The Makefile now builds with `-fno-common`.
- `hack.pri.c` incremented the low score word as a 32-bit value, so the carry into the high word never happened.
  All score arithmetic now goes through `score_get()` / `score_add()`.
- `hack.pri.h` had declarations after its closing `#endif`.
- The same name meant different map-cell bits in different modules (`CF_SEEN` was 0x20 in one, 0x08 in another).
  Cell types, cell flags, monster flags, object flags and redraw bits are now defined once in `hack.h`.
- `start_timer` stored its argument as an `int`, but a lit lamp passes a pointer: on a 64-bit system whose heap is above 4 GB
  the pointer lost its high bits and `lamp_tick` crashed 35 turns after the lamp was lit.  Every timer callback now has one
  signature (`void f(intptr_t)`), and the same cleanup made `cancel_slow_poison` stop matching until it was fixed.
- The hunger and regeneration timers were not in the save file's callback table, so a restored game never got hungry or
  regenerated (`savetest.py` now compares the hunger message before and after).
- Thrown ammunition that breaks was freed and then passed to `attack()`, which reads it.
- Several calls used a message buffer as the format string (`pline(linebuf)`): an object the player had named with a `%` would
  print garbage.  The printf-style functions are now checked at compile time.
- The `?` help command looked for `moves` only in the game directory; it falls back to the source tree's `data/`.
- Three pointers that the static analyzer showed could be null are guarded; none is known to happen.
- Names that were wrong: `put_gold_at` (it makes an object: `mkobj_at`), `shk_pos` (`shop_door`), and the ring-effect
  globals, which are named after the EXE's ring table.  `gv_XXXX` and `fn_XXXX` placeholders are gone from the source.
