# NOTES_m5 (src/hack.mon.c, EXE 0x7d0e-0x9049)

## Names (EXE -> file)
7d0e dochug, 8133 mhit, 81c6 m_move (static), 842d m_goal, 8668 door_goals (static), 86c8 m_cellcheck (static),
8777 steal, 88de m_throw, 8939 gold_goal, 8995 justswld, 89e5 youswld, 8a26 rloc, 8aca mnexto, 8bfc newcham,
8cdb makemon (now returns the monster, NULL if genocided), 8e54 mon_display, 8ef6 delmon.
Callers in other modules must use these names (m6 calls 842d=m_goal, 8939=gold_goal, 8995, 89e5, 8a26, 8aca, 88de, 8e54, 8ef6, 8777).
Signatures changed: dochug/mhit/steal take no args (act on global mtmp); makemon(const struct permonst *) -- callers passing 0x2662 / 0x264c
must pass &mon_extra[2] (guard) / &mon_extra[1] (shopkeeper).

## Facts
- DS:4604 is the GOLD list (nodes next,pos,amount@+4); DS:4608 is the floor OBJECT list (addgold@7b4a merges objects into it). hack.h has
  fobj/fgold swapped. m5 uses casts (gold_list/fgold). Gold amount is stored in struct gen.gflag (+4).
- monst+0x1c = gold carried (mw1c), monst+0x1e = chain of stolen objects (needs a pointer: mon_loot_get/set side table, see below).
- mb4 bits: 03 mode (1 = random walk), 04 sinv/inert, 08 invisible, 10 shape-changer, 20 cancelled, 40 "always shown", 80 "glyph on remembered cell".
  mb5 bits: 03 mstat (1 flee, 2 sleep, 3 frozen), 0c nonzero => does not attack (GUESS).
- permonst.mflags: 0x10 init fn(2)/newcham fn(0), 0x20 swallower fn(3), 0x04 per-turn fn(0), 0x80 goal fn(5), 0x100 regen, 0x200 regen x3.
- permonst.attk is a DS address (table base 0x1fa4), not a word offset as hack.h's comment says; the word before it is the special function code.
  Attack word: bits0-3 sides, 4-6 dice, 0x80 more, 0x100 effect fn follows (on hit), 0x200 set hit flag, 0x400 mask hit flag, 0x800 continue if hit flag,
  0x1000 effect fn follows (if hit flag).  Code offsets -> functions via attk_fn_table[] in hack.mon.c (uses current m6/m7 names).
- cell fl&7 type: 4 = door, 7 = room floor, <=3 impassable, 3 = (skipped by door_goals; secret door? GUESS). fl 0x20 = in view, 0x80 = remembered object.
- room.w[0..5] = door cells (0 terminated), room.w[6] = per-door bitmask (bit i set => closed door, m_cellcheck returns 2).
- steal() quirk kept: index chosen = max(0, rn2(n)-2): the last two inventory items can never be stolen.
- gv aliases used: 489c u_swallow (also digestion counter), 48a2 invisible, 48a4 blind, 48b4 see-invis, 48b6 stealth, 48a8 aggravate, 4850 run/fight mode,
  1772 hits this turn, 1774 hit accumulator, 484c special level number (0 on that level), 1c56 monster being fought (int in hack.h, compared truncated).

## NEEDS-GLOBAL / requests
- struct monst.mw1e must become `struct obj *` (stolen objects, +0x1e). Other modules reading it (m2 f2b?, m3, m6) should use mon_loot_get/set (proto_m5.h) until then;
  the table is not saved with the level file.
- gv_1c56 should be `struct monst *` (declared int).
- fobj/fgold in hack.h are swapped (see above).
- 48a8.. aliases above could be renamed in globals by the foundation owner (I use #define aliases in hack.mon.c, so a rename of gv_* breaks them: fix the aliases).

## Dependencies on other modules' current names (fix in the wrapper block at the top of hack.mon.c if renamed)
fn_4bf9 (nomul), fn_4d75 (line-up direction), fn_3d9e (monster to-hit), fn_d748, fn_d278, fn_dfe1, doredraw, fn_2aa8, fn_7bde, fn_cba4, addgold, fn_2c11,
fn_2b8b (returns struct monst*), roomat (returns struct room*), objnam, monnam, pline, and fn_9049..fn_a15b / fn_b492..fn_ba2e in attk_fn_table.
Cell-position arguments are passed as pos_t indices; m8's fn_d278/fn_d748 must accept pos_t.
