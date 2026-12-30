# NOTES_m1 (src/hack.cmd.c, EXE 0x043c-0x2aa8) -- command handlers

All 45 functions reconstructed (see the table).  `clang`/`gcc -std=c99 -Wall -Wextra -fsyntax-only -Isrc src/hack.cmd.c` is clean.

## Renames (funcs.tsv names -> new names; hack.cmd.h is authoritative)
fn_08ef -> potion_heal(int extra) | fn_188f -> static pos_is_you | fn_18ac -> static pos_in_view | fn_233b -> douse_tool(obj)
fn_29d3 -> losestr(n) | fn_2a15 -> prinv_wearing(obj).  `fn_29d3`/`fn_2a15` are kept as thin strong wrappers (other modules still call them).
dolook(pred, wait) and dodescribe_under(pos) are real functions; all handlers keep their cmdtab names.

## Facts established
* Handlers that take an object (dodrink doread dowear douse dolock dolist dotakeoff doputon doeat dowield dozap dodrop) are called with the
  object chosen by getobj(); `douse` dispatches on olet through a code-segment jump table (CS:148e): ! ? / * % " ) [ = , -> dodrink doread dozap
  "strange feeling" doeat douse_tool wield/unwield wear/remove/takeoff-shield ring on/off dolock.
* doread case 14 (identify) also has a CS table at 0xd9b (not decompiled): '!'|=1 '?'|=2 '/'|=4 + known, ')' '[' known, '=' known if spe!=0 |=8, then prinv.
* objknown[otyp] (DS:4de8): low nibble identified bits (1 potion,2 scroll,4 wand,8 ring), high nibble "tried" bits (0x10,0x20,0x40,0x80), first try = score +10.
* ofl: bits0-5 quantity, 0x40 lit, 0x80 unpaid(GUESS), 0x100 known, 0x200 cursed, bits 10-15 *signed* spe (hack.h's OBJ_SPE is unsigned -- not used here).
* Timer "slot" globals (value = index into timers[], 0 = none, -1 = permanent from a ring): 489e speed, 48a0 confused, 48a2 invisible, 48a4 blind,
  48a6+2*k ring slots k=0..13 (teleportation, aggravate, hunger, monster creation, berserk(48ae), regeneration, searching, see-invisible(48b4), stealth,
  another chance(48b8), poison res, fire/cold res(48bc), prot. from magic, adornment(48c0)).  start_timer extends an existing timer when *slot != 0.
* Other u-globals: 4884 lit lamps, 488a/488c str/strmax, 488e damage bonus, 4890 to-hit bonus, 4892 "in a shop" (wands/read fizzle... zap says Nothing happens),
  4894 umconf, 4896 hunger state, 4898 trapped, 489c swallowed, 4776 shopkeeper monster, 487e exp, 484e "time passes" flag, 484a message state (3 = list printed).
* Monster flag bytes: mb4 & 3 = speed (2 slow, 3 fast), 0x08 invisible, 0x10 chameleon, 0x20 cancelled, 0x40 detected, 0x80 redraw; mb5 & 3 = 1 flee / 2 sleep / 3 frozen.
  mdat.mflags 0x40 = gaze (mirror reflects: evil eye, cockatrice), 0x8000 = undead (cross).  permonst.m7|m8<<8 is the AC word read by wand of striking.
* Cell flag byte: &7 type (3 secret door -> 4 door, 4 = door for the key test), 0x08 remembered, 0x10 lit, 0x20 in view, 0x40 redraw.
* Scroll order: 0 enchant armor 1 confuse 2 destroy monsters 3 scare 4 ressurection("another chance" timer 40, message "blank") 5 remove curse 6 enchant weapon
  7 create monster 8 damage weapon 9 rust armor 10 genocide 11 light 12 teleport(=EXE 582b, m3 calls it tele) 13 gold detection 14 identify 15 magic mapping 16 fire 17 charge.
  After reading: rn2(100) > (scroll_cost[otyp]*ulevel)>>1 => "The scroll vanishes!" (scroll_cost = DS:3449, copied as a static table).
* Wands: 0 light 1 trap detection 2 create monster 3 wonder(rn2(18)) 4 digging 5 striking 6 slow 7 speed 8 frighten 9 cancel 10 tele monster 11 invisible
  12 polymorph, 13..17 rays via buzz(type-13, pos, delta, rn1(10,5)+36-2*type).  Wands 5..12 call bhit() first; "Gzap!" for >5.
* Tools ('"'): 0 sphere of power 1 mirror 2 cross 3 tinderbox 4 lantern 5 torch 6 flask of oil.  Lamp oil = high byte of ofl (+0x32 when filling).
* doeat: foodtab nutrition (DS:4a7e stride 6) = 900 200 75 40 250 80 50 50 80 100 80 (static copy); hunger clock is timers[0].when - moves.
* dosave: the EXE dumps its whole data segment (int21h f5a4) -- not portable.  `port_savegame()` (weak fallback returns 1 = "Save lost!") must be provided.
* gv_4f52/gv_4f54 printed by 'version' are most likely the DOS version bytes (startup code), kept as in the EXE.

## NEEDS (for the integrator / other owners)
* NEEDS-FUNC `int port_savegame(void)` (EXE f5a4), declared in hack.cmd.h, weak fallback in hack.cmd.c.
* NEEDS-FUNC `cornline()` (EXE f063) -- declared in hack.inv.h, not defined anywhere yet; doinv/dounpaid/dodescribe call `cornline(NULL, 1)`.
* hack.h: `mon[8][7]` / `mon_extra[3]` must be non-const: scroll of genocide writes mlet = 0 (casts away const; crashes if placed in .rodata).
* hack.h: struct monst.mw1e should be `struct obj *` (dodrop into a swallower uses mon_loot_get/set from hack.mon.h); gv_1c56 should be `struct monst *`
  (dofight stores the truncated pointer, as m5/m7 do).
* hack.h fobj/fgold are swapped (DS:4604 = gold piles, DS:4608 = floor objects); hack.cmd.c uses casts.
* start_timer() arg for lamp_tick is a pointer (struct obj *); m3's `intptr_t` convention is used (set_timer wrapper casts the K&R call).
* Name mismatches: none (all callees use the current real names from the other modules' headers: bhit, buzz, strange_feeling, add_nutrition, obj_uncurse_plus,
  obj_enchant_minus, cantdrop, pickup, ringoff_effects, nomul, make_blind, splitobj, eos, tele, movemon, unlight, cancel_slow_poison, roomat, addobj,
  prinv, listinv, discover_class, set_glyph, mark_cell_dirty, show_background, show_you, ask_key, getlin, vision_off/on, clear_dirty_rect, search_cell,
  delmon, mnexto, rloc, newcham, makemon).  EXE d28b takes only the cell (the extra stack word seen in doread is junk); EXE e41c is static in hack.pri.c so
  dosearch has its own copy (`for_each_cell_between`).
* Uncertain (GUESS): meaning of ofl 0x80 (unpaid), cell types 5/6/7 names, flags_mv (gv_4850), the identity of scroll 4 ("ressurection"), dolock's unbounded door
  search (bounded to w[0..5] here; EXE has no bound).
