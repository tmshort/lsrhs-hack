# NOTES m3 (src/hack.misc.c, EXE 0x41da..0x5f55)

## Library-name corrections (funcs.tsv has several swapped)
- f0174 is `sprintf(dest, fmt, ...)` (not a number formatter); f0127 is `printf`; f6d3 = puts + "\r\n"; f6c2 = puts without newline.
- f422 = **read**(buf,1,n,fd), f449 = **write**(buf,1,n,fd), f45f = close(fd), f438 = **unlink**(name) (0 = ok), f3fe = open (0 = failure), f374 = exit, f560 = unlink node from list, f546 = find node by pos, f819 = signed long compare (flags), f49f = malloc.
- ef39 (scr_init) is used as "clear screen / reset video" in done(), panic(), doshell(); mapped to port_cls() (GUESS).

## Renames (old -> new); compat `#define`s are in hack.misc.h
levelname_a->set_levelname, levelname_b->delete_levelfiles, fn_4447->savemon, fn_46cc->restmon, fn_4849->obj_add_count,
fn_4bf9->nomul, fn_4d75->mon_line_to_you, fn_4ff7->eos, getdirkey->splitobj, unblind->make_blind (starts blindness for n turns;
the real "You can see again" callback is vision_on/fn_e353), fn_5500->regen_hp (timers[1]), goto_level_msg->losexp, docrt->tele
(EXE 582b is the **teleport** routine, not a redraw), fn_5881->teleds_random, fn_5e6d->shop_getchar, setup_you recomputes strength
derived stats (tables DS:11bf damage, 11f5 to-hit, 122b weight capacity, indexed by strength 0..26).
Signature changes: done(const char *how) ("died"/"quit"/other=escaped; compared with strcmp, the EXE compared the DS addresses
of those literals); alloc is defined weak (port.c's strong one wins; either is fine); start_timer left unprototyped (see below).

## hack.h name mismatches (m3 uses the EXE-verified meaning)
- Options: DS:4854 = passgo (hack.h: opt_take), 4856 = clear (hack.h: opt_passgo), 4858 = take (hack.h: opt_clear), 485a = takeask, 485c = list.
  (f5012 sets them by name; main sets 4856/4858 to 1 as defaults.)  hack.misc.c aliases them locally.
- gv_4774 is a `struct room *` (shop room; killed() clears its +0x16 flag), gv_4776 = shopkeeper monster,
  `shkp` (4778) is the shop **door position** (pos_t), not a monster.  shk_name/shk_type (477a/477c) are strings.
- DS:129a is a `const char *` (HACK istring= canned input), not int: kept as a file-static in hack.misc.c.  DS:1660 (`gv_1660`) is the
  input-line cursor into linebuf; globals.c initialises it to NULL (EXE: DS:48fa) -- shop_getchar fixes it up.
- gv_48a4 = Blind, gv_48a0 = Confusion (timer slot), gv_48ba = poison resistance, gv_4896 = hunger state 0..3, gv_488a/488c = Str/max Str,
  gv_488e = damage bonus, gv_4890 = to-hit bonus, gv_487e = exp threshold, gv_4884 = count of lit lamps, gv_4892 = no-teleport,
  gv_489c = swallowed flag?, gv_4850/4852 = running state (nomul), gv_48aa/48b0 = hunger modifiers.
- timers[0] = hunger timer, timers[1] = regeneration timer (DS:4780 / 478a).
- plname default: globals.c sets a static string but the EXE starts with 0; doset1 only frees names it allocated itself.

## NEEDS-GLOBAL / NEEDS hack.h changes
- `unsigned char objdisc[18]` DS:4de8 (otyp-indexed discovered bits: 1 potion, 2 scroll, 4 wand, 8 ring; doread uses 4df6 |= 2). Declared extern in hack.misc.h.
- `struct timer.arg` is `int`, but callers pass pointers (lamp_tick(obj), attk_tab functions with a monster, etc.).  Change it to `intptr_t`
  (and main_loop must call fn(arg) accordingly).  start_timer takes `intptr_t arg`; keep it declared K&R (`int start_timer();`) or cast at call sites.
- `monst.mw1e` (monster inventory head, +0x1e) is `int` in hack.h; should be `struct obj *`.  hack.misc.c copies it via memcpy helpers so it works either way.
- `fobj` (DS:4604) and `ftrap` (4606) lists have 6-byte nodes in the EXE (next,pos,word); only `fgold` has 8-byte nodes with an amount.  savelev/getlev
  store fobj as (pos, olet, otyp) and ftrap as (pos, flag word); ofl of floor objects is NOT saved (same as the EXE).
- roomat() now returns struct room * (hack.lev.h); good.

## Level file format (portable replacement for the EXE's raw struct dumps)
levl[3680] raw, moves(16-bit), nroom, 15 rooms x 12 words, trailer {4772, room index+1, shopkeeper-present, door pos, name string, type string},
xupstair, xdnstair, [shopkeeper monster first if present], monsters..., end marker (word 0), fobj (pos,olet,otyp)... 0, ftrap (pos,flag)... 0,
fgold (pos,flag,amt)... 0, room-bound timers (read back and discarded -- the EXE also drops them), 0.
Monster record starts with template index (1..56 = mon[][], 57..59 = mon_extra; 0 = end marker); genocided template (mlet==0) records are skipped on load
with their inventory.  Inventory restore reverses list order each save/load, like the EXE.  Missing-HP catch-up uses elapsed turns (restmon).
hack.lst keeps the EXE record layout (10 x 66 bytes: level word, points long, name[40], killer[20]).

## Guesses
- Zero divisor in restmon's `elapsed % (18 - mhd)` is skipped (EXE would fault).
- `timer_arg_is_room()` replicates the EXE test 0x4609 < arg < 0x4772 (room pointers as DS addresses); it can never be true in the port, so
  room-bound timers are simply never saved (the EXE discards them on load anyway).
- start_timer: table-full case returns without storing (the EXE overruns into DS:4848).
- done(): killer strings > 19 chars are truncated in hack.lst records (EXE overran into the next record).
- Shop table (DS:14c8, 32 entries a..z then A..F) strings are verbatim, including the trailing spaces / "\r\n" used for two-column display; "a shield" has ofl 0x23 in the EXE data.
