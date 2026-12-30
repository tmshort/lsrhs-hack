# NOTES_m4 (src/hack.lev.c, EXE 0x5f55-0x7d0e)

## Names (EXE -> hack.lev.c)
5f55 mklev | 64de dodoor (legacy wrapper fn_64de) | 66f7 mkcorr_line | 6730 dig_corridor | 6abc join_rooms | 6c74 pick_set_member |
6d05 find_room_via_corridor | 6e3a makemaz | 729f mktrap | 72ef mkgold | 734d create_room | 7521 draw_wall_line | 758c mkshop |
76f6 main_loop (+ new main() = port_init(); main_loop()) | 7af7 roomat | 7b4a addobj (was "addgold"; `#define addgold addobj` kept) |
7bde unlight (wrapper fn_7bde) | 7c1d cancel_slow_poison (wrapper fn_7c1d) | 7c55 dist_manhattan (wrapper fn_7c55) | 7cb2 movemon (wrapper fn_7cb2).
Legacy wrappers exist because other modules still call the fn_XXXX names; remove when callers are renamed.

## Facts established
- Cell type = levl[p].fl & 7: 0 stone, 1 room corner, 2 straight wall (only these become doors), 3 secret door (e473 search turns it into 4),
  4 door (glyph 0xce), 5 doorless door (glyph 0xb1), 6 corridor (glyph 0xb1), 7 room floor (glyph 0xb0).  Glyphs are CP437 box-drawing
  (0xda 0xc0 0xbf 0xd9 corners, 0xc4 horizontal, 0xb3 vertical).  Flag bits: 0x10 lit, 0x20 scratch mark (corridor search / maze unvisited;
  display code reuses it), 0x80 gold/object here.
- struct room: lx/hx/ly/hy are the WALL rectangle (floor = +1..-1).  w[0..5] = door cells (0-terminated), w[6] = cleared at creation (m5: per-door
  bitmask), fl = room kind: 0 ordinary, 1 shop, 2 and 3..11 other special kinds (set in mklev with 1/(35-dlevel)); rooms[nroom].fl = -200 terminates.
- **DS:4604 is the GOLD list and DS:4608 is the floor OBJECT list** (hack.h's fobj/fgold are swapped; m5 found the same). mkgold(72ef) pushes onto
  4604, addobj(7b4a) merges into the list given (4608 on death-drop, monster inventory otherwise).  e596 (m9 "put_gold_at") is really mkobj_at(pos):
  it calls cdee(gv_1748 = object class, 0 = random) and sets pos on the new head of DS:4608.  m9 should rename.
- DS:4774 = shop room (struct room *), DS:4776 = shopkeeper (struct monst *), DS:4778 = shop door position (hack.h calls them monst*, monst*, shkp monst*).
  I use casts (shop_room/shopkeeper/shop_door macros).
- gv_484c = bottom-level number rn1(6,25) set at game start; mklev builds the maze when dlevel == gv_484c and clears it.  mktrap uses rnd(9) (no trapdoor)
  when it is 0, else rn2(10).
- gv_1748 = object class selector for mkobj_at (shop stocking); gv_48d6 is only a temp in makemaz (not needed).
- Shop table at DS:1712 (keeper, type name, class): Ralph/Random Shop/0, Paul/Potionary/!, Fred/Food Mart/%, Greg/Gem Store/*, Aaron/Armory/[,
  Mark/Magic Shop//, Richard/Ring Store/=, Warren/Weapon Shop/), Steve/Scroll Store/?.  A shop is made with prob 1/3 per level; kind = rnd(8) with prob 1/3
  else 0 ("Ralph", class 0).
- create_room reads cells at x = -1 (DS bytes 0x376e..0x379d, strings) when lowx == 1; reproduced with pre_levl[] (flag bytes only).
- makemaz: nodes at odd x (1..77), even y (0..20) form the maze; object/monster/etc. picks only use x = 1+2*rn2(37), y = 2*rn2(8) (EXE quirk kept).
  The guard (mon_extra[2]) is put on the LAST TRAP CELL chosen (EXE reuses that variable) and carries an olet '"' otyp 0 object with spe 2..4 (the Amulet).
  DFS stack is 200 entries; when full, entries without unvisited neighbours are pruned.
- main_loop: per-turn order = moves++, movemon (only on even turns if gv_489e), 1/60 (1/30 if gv_48ac) random monster + rloc, gv_48a6 (ring word 0) 1/95 docrt,
  gv_48b2 (ring word 6) => dosearch, timers (when == moves: clear, *flagp=0, fn(arg), msg via nomul(0)+pline), death handling (rings otyp 9 are life-saving: used up,
  hp += hpmax/3; all inventory dropped on the floor or into u_stuck's loot), then input/redraw.  gv_484e = "turn used" flag, multi<0 helpless, multi>0 repeat count.
- gv_488a/488c = Str/Strmax: 14, or rn1(6,12) with prob 1/20.  u_lev=1, hp=hpmax=12 at start.
- ef39 (scr_init) = clear screen + reset scr_x/scr_y/scr_lasty/gv_484a/48ca/48cc; ef73 = cursor home; ef86 = remember message column (scr_lasty=scr_x when row 0);
  f34e = wait for space/CR/LF.  All implemented as statics in hack.lev.c on top of port.h.

## NEEDS-GLOBAL / issues for the integrator
- `lib_check_savefile` (EXE f5d1: returns 0 if hack.sav existed and was restored): hack.lev.c has a WEAK fallback returning 1 (always a new game);
  a real restore must be provided (port or m3).
- hack.h: gv_4774 -> `struct room *shop_room`, gv_4776 -> `struct monst *shopkeeper`, shkp (DS:4778) -> `pos_t shop_door`; fobj/fgold swapped; struct timer.arg should be
  `intptr_t` (lamp timers pass a struct obj * as arg; unlight() compares `(int)(intptr_t)obj`, the main loop calls `fn(arg)`).
- stubs.c (generated) now conflicts with the real signatures of mklev/roomat/addobj (void/pointer returns): regenerate or delete those stubs.
- m3 done(): the EXE compares its argument by pointer identity with DS strings "died"/"quit"; I pass the literal "died".
- m9 names e596 `put_gold_at`; it is mkobj_at (see above).  fn_e41c (for_each_cell) is static in m9 so hack.lev.c has its own copy.
- Callers in other modules should switch from fn_64de/fn_7bde/fn_7c1d/fn_7c55/fn_7cb2/addgold to dodoor/unlight/cancel_slow_poison/dist_manhattan/movemon/addobj.

## Guesses
- CT_SDOOR/CT_NODOOR names; CF_LIT/CF_OBJ; u_fast/u_aggravate/u_hallu/u_searching/u_lifesaved/u_run meanings; scr_* behaviour; out-of-range cell reads beyond
  levl[] (treated as stone); roomat() bounded to 15 rooms (EXE kept scanning DS); make_corr/dodoor guard against off-map writes.
