# Foundation notes: facts, decisions, and everything uncertain

These are the notes from the first analysis pass (the foundation). They describe the EXE; the source has
since been edited by hand and is no longer generated: `tools/first-pass/gen_foundation.py` is retired and must not be
run (it would overwrite `src/hack.h`, `hack.*.h` and `globals.c`).  Names in this file and in `names.tsv` / `funcs.tsv`
are the original placeholders; the current names are in the source, where each function carries an `EXE fXXXX` comment.

## Address-name trap
In analysis/functions2.txt, "FUN_1000_" was replaced by "f", so `ff616` is code offset 0xf616 and `f0127` is 0x0127.
funcs.tsv uses real hex offsets (0x....).

## Verified facts (checked against bytes / disassembly)
- File layout: 0x200-byte MZ header, code 0x200..0xfa3f (segment 1000, 0xf840 bytes), data image 0xfa40..0x14a33
  (0x4ff4 bytes = DS:0000-4ff3), DS:4ff4-5090 uninitialized.
- **RNG** (code f616): 16-bit LFSR, state at DS:4fa8, init 0, `randomize` adds DOS time (DX+CX). 9 rounds of
  `x = 2x + (parity_even(hi(x) & 0xb4))`, `rn2(n) = x % n`. rnd=rn2+1 (f639), rn1(x,y)=rn2(x)+y (f640),
  d(n,x)=n+sum n*rn2(x) (f64c). port.c reproduces it; unit-checked against a Python transcription of the asm.
  *Not* identified from a second run of the real EXE (needs DOSBox-X trace) -- see "Open" below.
- **Positions** are DS addresses of 2-byte level cells: `pos = 0x379e + 2*idx`, `idx = x*23 + y` (f58c).  The level is
  80x23.  hack.h uses `pos_t` = idx.  Direction deltas (DS:4972): -1,22,23,24,1,-22,-23,-24,0 (n,ne,e,se,s,sw,w,nw).
- Level map levl = DS:379e..45fd; xupstair=DS:45fe, xdnstair=DS:4600; fmon=4602, fobj=4604, ftrap=4606, fgold=4608;
  rooms[15] x 0x18 bytes at 460a (nroom DS:4dfc); timers[20] x 10 bytes at 4780 (when,fn,arg,msg,flagp).
- Monster template = 16 bytes (not the repo's 8); table DS:22a6 is mon[8][7]; extras at 2632 (vampire bat), 264c (shopkeeper),
  2662 (guard).  Instance = alloc(0x20) with a private copy of the template at +6.  mlet==0 means genocided.
- Command table DS:286e (74 x 6 bytes name,arg,key,handler) and keymap DS:2a30 (128 words -> cmd entries) decoded;
  handler addresses give HIGH-confidence names to 47 functions (funcs.tsv).
- Appearance tables (potions 18, scrolls 18, wands, rings 18) are pointer arrays that `main_loop` shuffles via f4c6b.

## Decisions
- Struct sizes are NOT binary-compatible with the EXE (no packing, no 16-bit ints); field offsets are listed in comments.
- Prototypes are `int f();` until a module owner resolves signatures (C99 allows it; pedantic builds warn).
- Screen layer: plain ANSI escapes + termios, no curses (80x25).  Keyboard: ASCII or 0x100|scancode for extended keys.
- File names: `hack.lst`, `hack.sav`, `level.N` relative to cwd or $HACKDIR; backslashes converted.
- `analysis/ds_image.c` is the verbatim DS and is NOT compiled (it used to live in src/; it is not in the repository,
  `tools/regen_analysis.sh` recreates it); consult it for any table not yet decoded.
- 9 modules rather than 6-8: sizes 4.9-7.6 KB each; merging any two exceeds 10 KB.

## Uncertain (do not trust without checking against decomp.c / DOSBox-X)
1. Names with confidence L or M in names.tsv/funcs.tsv.  In particular: u_lev vs str at 487c/488a/488c, u_ac sign, u_score (4886/4888,
   long?), gv_4774/gv_4776 (monster pointers), gv_486e (u_stuck), uarms (486c), u_oldx/u_oldy (4870/4872).
2. `permonst` fields m5..m9, mflags, m14 are *unnamed*: only mlet, mhd (+3, unaligned word) and attk (+10) are verified.
   Per-monster values (e.g. bat 28 00 02 00 00, lizard 0c 00 05 00 00) probably are speed/ac/level/damage; monster module owner decodes.
3. `attk_tab` (DS:1fa4..20d3): words are function offsets (b839,b93c,ba2e,b492,9049,9069,9112,...) followed by small args.
   The word immediately before `permonst.attk` is the handler called by makemon when mflags&0x10 (call with arg 2).
   Semantics of args unknown.
4. Cell flag byte `rm.fl`: bits 0x03 (type?), 0x08, 0x10, 0x20 observed; not named.
5. `struct obj.ofl` bit layout inferred from Lattice MSB-first bitfields; spe at >>10 is supported, others are guesses.
6. Object class tables DS:2bf4..3100 (armor/potion/scroll/wand/ring/weapon names with 1-byte prefix such as "4,9,B,G,restore strength")
   and DS:4a7a (foodtab), 4b50/4c6e/4d10/4dc4 (class setup arrays in d1b1 calls), 4de8 (otyp-indexed byte table), 48a6 (otyp-indexed words),
   DS:3500..3650 (bot() format strings) are NOT decoded into typed tables: still present only as strings/ds_image.
7. Timer initial contents (DS:4780..4847) include non-zero bytes (e.g. 4780=0x03e8); `globals.c` emits only `when`/`arg` of non-empty slots -- verify.
8. Module boundaries come from link order (functions and DS string pools are laid out in source-file order); a few small functions near
   boundaries (0x2aa8, 0x41da, 0x5f55, 0x7d0e, 0x9049, 0xa665, 0xbbda, 0xd8b5) could belong to the neighbouring file.
9. f0063 (747 B) "scr_write" and f0127 "lib_printf" are guesses (the strings attributed to them in functions2.txt are
   artifacts of small-integer immediates matching string offsets; many of the "strings" listed per function are bogus).

## Open (needs runtime, not static analysis)
- Verify rn2 sequence by tracing the real EXE under DOSBox-X (seed after a known `randomize`).
- Whether Lattice's `int21h AH=2Ch` seeding is the only entropy source (looks so).
- Start-of-game shop prices/menu tables (strings at 0x12b0..1632; table DS:1290..1632) not decoded.

## DOS / BIOS calls found (all replaced by port.c)
int21h: AH=2Ch time (f609), AH=07/08 getch (f6bb), open/create/close/read/write (f3fe,f422,f438,f449,f45f), exit, spawn COMMAND.COM (f670),
version/env (start-up).  int10h: set cursor (ef22), cursor shape/video mode (ef39,ef73), read cursor (ef86), scroll/clear (efa7), write char (f015).
