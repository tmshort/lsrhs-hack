# m2 (hack.obj.c) notes

## Renames (old placeholder -> new)
fn_2aa8 ringoff_effects | fn_2b8b bhit | fn_2c11 buzz | fn_2ff5 zhitm | fn_3127 strange_feeling | fn_31dd add_nutrition |
fn_332d obj_uncurse_plus | fn_336c obj_enchant_minus | fn_3465 cantdrop | fn_3515 pickup | fn_3d9e mhitu_roll.
Kept: docall attmon_to_hit(=thitmonst, to-hit roll) attack(=hmon, damage after a hit) killed hit_msg miss_msg dothrow.
Return types changed to void/real types (stubs.c's `int f()` weak stubs will need regenerating).

## Facts verified in disassembly
- Lattice switch tables live in CODE (cs:) next to the function: 2c66/2f16 (ray symbol, bounce 'alt' step), 3425 (docall class -> name table).
- Ray symbols are CP437: 0xb3 (|) for delta +-1, 0xc4 (-) for +-23, '\\' for +-24, '/' for +-22.
- buzz(): range is decremented every step (-1), a hit costs 2 more, bounce costs 1 more; hunger: add_nutrition's state-2 test is
  `(cond ? 0x4b : 0x96) == 0`, always false in the EXE (reproduced).
- DS:4608 is the FLOOR OBJECT list (pickup/dothrow/place), DS:4604 is gold (gold detection) -> hack.h's `fobj`/`fgold` names are swapped.
  hack.obj.c reaches it through floor_objs() (casts &fgold); change that single helper when hack.h is fixed.
- Flag semantics found: obj.ofl 0x40 lit, 0x80 no-merge, 0x200 cursed, bits10-15 signed spe, low 6 bits count; monst.mb5&3 = 0 normal /
  1 fleeing / 2 busy / 3 helpless, mb5&0xc peaceful (cleared with "gets angry"); mb4&3==1 confused; mb4&0x10 chameleon-disguise (killed() resets data to
  mon[6][6]); permonst.mflags 0x0003 item-liking, 0x400/0x800 cold, 0x1000/0x2000 fire, 0x4000 large, 0x8000 sleep/death-proof (all GUESS names).
- gv names used (macros at top of hack.obj.c): 489c swallowed, 4890 to-hit bonus (+1/level), 488e dmg bonus, 487e exp, 4892 in-shop (throw forbidden,
  pickup calls addtobill), 4894 confusing touch counter, 4896 hunger state, 4850 run mode (<4 = show messages), 1772 monster-hit counter, 48d6 getdir delta,
  48be magic resistance, 48bc fire/cold resistance, 48a6.. ring-effect words indexed by ring otyp (0..13).
- killed() mutates the guard (DS:2662) and shopkeeper (DS:264c) templates in place (+defence, +level): mon_extra must be non-const.

## NEEDS-GLOBAL
- `int gv_48c0` DS:48c0 (ring otyp 13 effect slot).
- globals.c: mon_extra[] must not be const.
- hack.h: monst.mw1c/mw1e -> `struct obj *minvent` (m5's accessors mon_loot_get/set are used meanwhile).
- (Uses m8's called_potion/scroll/wand/ring and objknown from hack.inv.h; m5's delmon, mon_loot_get/set; m9's pline/getlin/ask_key/addtobill/shop_walk_out;
  m8's obj_weight/put_map_char/show_background/prinv/useup/objnam/doredraw.)

## Name mismatches with other modules (still placeholder at time of writing)
Calls to fn_4bf9 (=nomul(n)), fn_29d3 (m1), fn_7bde (put out light for obj + cancel its timer), setup_you(otyp) (m3), merged (m3), monnam(fmt,mon) (m3).
m3's `getdirkey` (f5222) is really splitobj(obj) and `fn_4849` is obj_add_count(obj,n), `fn_4ff7` is eos(); m4's `addgold` (f7b4a) is really
place_object(obj, &list, pos) -- hack.obj.c carries static copies of these four so it does not depend on them.
