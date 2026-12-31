# NOTES_m7 -- hack.move.c (0xa665-0xbbda)

## What the six functions really are
| EXE | name now | what |
|---|---|---|
| a665 | `domove` | one step of move/run/fight (cmd arg 0x10..0x50): pit/beartrap hold, swallowed attack, confusion, "You cannot escape from %s%s!", bump into monster (mflags&8 -> special hook(1), else attmon_to_hit+attack), corridor following (passgo), door locks, room entry/exit effects, run-stop heuristics, gold pickup, object pickup, trap triggering |
| b492 | `room_slide_walls(int room_index)` | timer callback: sliding-wall room ("You hear a loud grinding noise."); one wall of the room advances one cell per call, pushing objects/monsters, crushing traps/gold, killing you if you are in the way (killer "sliding wall") |
| b839 | `room_explode` | timer: explosion if you carry a `"` object with ofl&0x40 (worn amulet?); 8d8/4d8 to monsters in the room by mflags 0x2000/0x1000; 8d8 (or 2d8 if gv_48bc) to you; killer "explosion" |
| b93c | `room_boulder` | timer: fires a rock/boulder ray (buzz(rn2(5), corner, diagonal, 30)) from a random room corner; re-arms rn1(10,10) |
| ba2e | `room_summon` | timer: "You hear a plink." + random monster; re-arms rn1(10,5) |
| ba8a | `rhack` | reads one key (port_getkey), `cmd = cmdtab[keymap[key]]` (or repeats last_cmd while multi != 0), asks getobj/getdir per the command word, sets run_mode/multi, calls handler |

attk_tab[0..3] = {b839, b93c, ba2e, b492} are *timer callbacks* (room special types), not monster attack handlers.
`start_timer(dur, fn, arg, 0, 0)`: **arg is the room index in rooms[]** here (the EXE passed a 16-bit room pointer;
struct timer.arg is an int in hack.h so a 64-bit pointer would not fit).  The callbacks therefore take `int room_index`.

## Command word (rhack): `w = cmd->arg | cmd->key << 8`
0x000f getobj class index (table DS:2698: 0 none, "-","+","]","%","!","?","(","/","=/?!") used when 0x2000 set;
0x0070 run mode = arg>>4 (1 move, 2 run, 3 walk-run, 4 fight, 5 kill; >1 adds 0x50 to multi); 0x0080 prompt flag for getdir;
0x0700 fixed direction index, 0x0800 fixed direction present, 0x1000 ask for direction (getdir), 0x2000 ask for object,
0x4000 keep repeat count (else multi=0), 0x8000 command takes a turn (sets DS:484e).
DS:26b2 = last command pointer (static `last_cmd` here); repeated while multi != 0 unless it was `donumber`.
DS:48ce = last key (gv_48ce).  Extended keys: DOS getch returned 0 then the scan code; the port returns 0x100|scan; rhack masks to the scan code (GUESS).

## Cell flag byte (levl[p].fl) -- confirmed meanings
`fl & 7`: 0 rock/blank, 1 wall corner, 2/3 wall (horizontal/vertical via neighbours), 4 door (lockable, becomes 3 when a type-10 room closes), 5 doorway,
6 corridor, 7 room floor.  `& 0x10` lit, `& 0x20` seen/remembered, `& 0x80` pending display, `& 0x40` dirty, `& 0x08` skip generic redraw.
Glyph byte: 1 = you (smiley), 0x3c '<', 0x3e '>', 0xb0 floor, 0xb1 corridor, 0xb3/0xc4 vertical/horizontal wall, 0xce door, 0x24 gold, 0x5e trap.

## Room special types (struct room.fl at +0x16); w[0..5] = door cells, w[6] = bitmask of locked doors
1 shop ("Welcome to %s's %s."; leaving with unpaid goods: "You escaped without paying!"), 2 sliding walls (arms timer b492 when you step from a door into the room; it locks the doors),
3 locks the entry door ("You hear a click."), 4 locks doors you step on from inside, 5 painted in strange colors (sad/happy messages),
6 explosion timer b839 + "smells funny", 7 smells funny, 8 evil + boulder timer b93c, 9 summon timer ba2e (no message on entry), 10 doors turn into wall when you step from a door into the room,
11 (0xb) "You feel unusually happy." / leaving: "You feel rather sad now."
Door lock test: `rn2(28 - gv_488a)` (488a is probably Strength) : nonzero -> "The door is locked." else "The door WAS locked."

## Traps (ftrap list, gen.gflag low byte = type, bit 0x100 = discovered)
0 trap door (levels fall while rn2(4)==0, rnd(8) damage each), 1 water (rust 1/3), 2 sleeping gas (nomul(-d(dlevel/10+1,8))), 3 bear trap, 4 arrow,
5 dart (poison 1/(6-dlevel/10)), 6 teleportation (calls f582b, m3's `docrt`, which is really the random teleport), 7 pit, 8 falling rock (1/(u_ac>>2) hits), 9 monster trap ("Blat.").
Trap damage dice counts use the triangular numbers DS:1bc4 = 1,3,6,10,15,...  `thitu` = f3d9e (m2 `mhitu_roll(lev,dmg,count_hit)`): the EXE passed the DS address of the
string "arrow"/"dart" as third argument, i.e. just a non-zero count_hit flag; the killer string is a separate literal ("arrow" 1e5e, "dart" 1e8e, "pit", "rock", "explosion", "sliding wall").

## Name mismatches / hack.h facts discovered
* hack.h option names are shifted: DS:4854 = `passgo` (hack.h `opt_take`), DS:4856 = `clear` (hack.h `opt_passgo`), DS:4858 = `take` (hack.h `opt_clear`) -- see f5012 order passgo,clear,take,takeask,list.
* hack.h list heads are swapped: DS:4604 (`fobj`) holds **gold** piles (gen: next,pos,amount@+4); DS:4608 (`fgold`) holds the floor **objects** (addgold@7b4a merges there).
* gv_48a0 = confused, gv_48a2 = invisible, gv_48a4 = blind (timer message strings at DS:4ed6/4f14), gv_4884 = carrying light/see in the dark, gv_48ae = set with confusion by potion 1 (makes bumping into a monster start an auto-fight; GUESS name).
* gv_4898/489a = turns stuck / 0 beartrap 1 pit; gv_489c = swallowed/held (moves attack u_stuck); gv_4892 = shop visit counter; gv_4772 = -1 when you leave a shop unpaid; gv_477e = shop bill list.
* gv_4850 = run mode (see above), gv_4852 = "first step done", gv_484e = "turn used" flag, gv_1c56 = fight target (a monster pointer; stored as a truncated int by all modules).
* m3's `docrt` (f582b) is the teleport routine; `fn_5881` (f5881) places you on a random free floor cell; `fn_4bf9` = nomul(n); `fn_4d75(1)` = direction (dirs[] entry) from mtmp to you.
* m5: f8aca = `mnexto`, f8e54 = `mon_display`, f8a26 = `rloc`, f8ef6 = `delmon` -- used under those meanings here (sliding wall: pushed onto floor -> mon_display, onto non-floor -> rloc).

## Deviations / GUESSes
* Null `u_room`/`roomat()` results (which would have dereferenced DS:0x16 in the EXE) are guarded.
* Door loop for room type 10 stops at w[5]; the EXE ran to w[6] inclusive (only differs for six-door rooms).
* Sliding wall objects destroyed against a non-floor cell are freed before the display update; the EXE read the freed node, I use saved values.
* `fight_target_mon()` finds the monster for gv_1c56 by scanning fmon (truncated pointer compare); not found -> no direction change (EXE would use a dangling pointer).
* 64-bit: u_score/u_gold arithmetic is masked to 16 bits like the EXE.

## NEEDS-GLOBAL
none (DS:26b2 `last_cmd` is file-static).  Compat aliases `fn_ba8a`, `fn_b839`, `fn_b93c`, `fn_ba2e`, `fn_b492` are defined in hack.move.c so
existing references (main_loop, hack.mon.c attk_fn_table) link; `fn_b*` take `(int room_index)`.
