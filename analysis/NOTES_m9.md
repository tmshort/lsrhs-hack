# m9 (hack.pri.c) notes

## Function map (EXE addr: old name -> new name)
d8b5 bot; dab9 fn_dab9 -> clear_dirty_rect; db10 pline (varargs, pline(NULL) repeats previous msg);
dd8a fn_dd8a -> topl_overlay (static); de64 -> ask_key(accept-string); deb9 -> getlin (reads into linebuf);
dfe1 -> swallowed_screen; e051 -> prl1(pos, dirs-delta, fn); e191 litroom; e207 -> vision_off(pos, redisplay);
e2f9 -> lamp_out; e353 -> vision_on; e41c -> for_each_cell (static); e473 seeoff_mon -> search_cell (per-cell search);
e57d -> set_cell_lit; e596 -> put_gold_at; e5c1 -> c_fix_new (static); e620 light_cell, e63f unsee_cell,
e6e3 unsee_if_visible, e719 see_cell_or_self (static; these 4 + d4a8 are the callbacks in the DS:3628/3664 table);
e73a -> shop_walk_out; e7c2 dopay; ea61 -> addtobill; eb01 -> sellobj; ecb3 -> subfrombill; ed22 -> getprice.
hack.pri.h carries compat #defines for the old fn_XXXX names (like hack.inv.h).

## Facts found
- Jump tables in Lattice live in the CODE segment (cs: prefix): deb9 table @0xdfb3 (6x key,handler), prl1 @0xe15e,
  getprice @0xeeb2 (10 object-class chars). Ghidra's decomp loses the case bodies (they lie outside the sized function).
- Dirty rectangle: gv_34fa=lx gv_34fc=hx(-1 clean) gv_34fe=ly gv_3500=hy; d28b grows it, d7cb draws+resets, dab9 settles
  (e5c1) without drawing and leaves hx=hy=0 (not -1).
- Cell flag byte: 7=type (3 secret door, 4 door, 7 room floor, 5/6 corridor), 0x08 seen, 0x10 lit room, 0x20 can-see,
  0x40 dirty/new, 0x80 gold here.  gv_48a4 = u.blind, gv_4884 = number of lit lamps (radius-1 light).
- e41c (for_each_cell): rectangle p1..p2 (cell indices), columns stepped by 23 cells; 3x3 around p is (p-24 .. p+24).
  EXE would loop ~64K times on an empty (inverted) rectangle; the port returns immediately (GUESS: never happens).
- Top line: two history buffers at DS:3560/35ba (0x5a each), gv_48c8 = current index, gv_48ca/48cc = end column of each,
  gv_484a state (0 idle,1,2 = --More-- pending / next message goes into other buffer,3 = line shown), gv_34ca = column
  after message, DS:34c8 = pointer to newest message text (static topl_ptr here). Messages are cut at 69 chars; a new
  message that does not fit (col+len>=70) gets "--More--" and waits for space/CR/LF. pline() copies the message
  (the EXE truncated the caller's buffer in place).
- scr_x/scr_y (DS:48c2/48c4) is a shadow cursor only set by gotoxy/home; writers add lengths by hand. getlin's backspace
  does not decrement scr_x (faithful to EXE).
- Status line at row 24: columns Gold 0xf, Hp 0x19, HpMax 0x1d, Ac 0x26, Str 0x2e, Level 0x36, ExpPts 0x39, hunger 0x42.
  Fields: gv_488a = Str, u_lev(487c) = experience level, gv_487e = exp points (printed "Exp %2d/%-5u").
- Shop: gv_4776 = shopkeeper (monst; mood = 2-bit field mb5 bits 2-3: 0 angry, 2 calm; gold = mw1c +0x1c),
  gv_4774 = shop ROOM pointer (hack.h wrongly types it struct monst*), gv_4772 = debt/grudge (-1 robbed),
  gv_477e = bill list of struct bill {next,obj,price} (hack.h types it struct obj*), gv_477a = shk_name (hack.h calls
  4778 shkp, 477a shk_name: 4778 is not used by m9; 4776 is the monster), room.w[0] = shop door cell, room.w[6] = bill-open flag.
  obj.ofl bit 0x80 = "on bill / marked". Gold node +6 (gamt in hack.h) also has bit 0x80 cleared in shop_walk_out.
- getprice: wands spe*50+rnd(7)*10 clamped [100,10000]; gem rnd(9)*200; ring otyp*80+rnd(10)*5; weapon
  weapon_cost[otyp]*(otyp<4?2:20)+spe*50; potion rnd(12)*50; scroll rnd(16)*100; food 4 (otyp!=0) / 8;
  armor spe*100+armor_cost[otyp or 2]*15; amulet table DS:377d; food-class ',' (rnd(3)+otyp)*200; min 2; times
  count (ofl&0x3f) except armor. Unknown class: EXE leaves the value uninitialised (port uses 0).

## NEEDS (for other owners / foundation)
- hack.h: gv_4774 should be `struct room *`, gv_477e `struct bill *` (struct bill is defined in hack.pri.h);
  gv_4776 is the shopkeeper (not 4778 'shkp').  m9 casts, so nothing breaks.
- stubs.c (generated) defines `int pline()`, `int dopay()`... which conflict with the real prototypes; regenerate.
- roomat (m4, f7af7) returns int in hack.lev.h: pointer truncation on 64-bit; m9 uses its own static room_at().
- glyphs 0xb0..0xce, 0x01 are CP437; port_putch writes raw bytes (swallowed_screen uses them).
- fn_4bf9 (nomul(0), m3) still K&R in hack.misc.h.
- No new globals required (topl buffers/pointer are static in hack.pri.c; DS:3560 buffers are used only by pline).
- Name mismatches: callers elsewhere still using fn_dab9, fn_de64, fn_deb9, fn_dfe1, fn_e051, fn_e207, fn_e2f9, fn_e353,
  seeoff_mon, fn_e57d, fn_e596, fn_e73a, fn_ea61, fn_eb01, fn_ecb3, fn_ed22 work via macros in hack.pri.h but
  argument conventions changed: ask_key takes a string, vision_off/prl1/search_cell take pos_t, fn args are pos_t callbacks.
