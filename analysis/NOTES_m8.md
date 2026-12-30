# NOTES m8 (src/hack.inv.c, EXE 0xbbda-0xd8b5)

## Verified facts
- Several functions use Lattice switch tables stored in the CODE segment (key,handler pairs, scanned from the last entry):
  objnam (cs:c53e, 10 classes), obj_matches (cs:cae0, 7 codes), obj_weight (cs:cc44, 10 classes).  Ghidra's decomp.c cannot follow them; all
  handlers were read from the disassembly (r2 on analysis/code.bin).
- **Floor-object list head is DS:4608, gold list head is DS:4604** (d5eb: 4608 -> returns obj->olet, 4604 -> '$').  hack.h names are swapped
  (fobj@4604, fgold@4608).  hack.inv.c uses fgold as the object list and fobj as gold.  mkobj links its new object at DS:4608.
- Cell flag byte (levl[p].fl): &7 type (0 stone,1 corner,2/3 wall,4 door-ish 0xce,5/6 corridor-ish 0xb1,7 room floor 0xb0);
  0x08 glyph shown/known, 0x10 lit, 0x20 seen this turn, 0x40 needs redraw, 0x80 pending remembered-glyph refresh.
  Glyph bytes are CP437 box chars: 0xda 0xd9 0xbf 0xc0 corners, 0xc4/0xb3 walls, 0xce, 0xb1, 0xb0, hero = 0x01.
- struct obj.ofl: bits0-5 quantity; 0x40 lit; 0x80 unpaid; 0x100 enchantment/charges known; 0x200 negative marker; bits10-15 signed spe;
  tools use the byte at bits 8-15 as fuel ("(%d part%s full/left.)", lantern refillable when <= 0x32, torch initial 0x1e).
- cmd.key: bit 0x08 = "is a direction"; low 3 bits index dirs[].  getdir returns/stores dirs[..] in gv_48d6 (= current direction delta).
- keymap[] file format (savekeys/loadkeys): 128 little-endian words, each = (cmd entry - 0x286e)/6 = cmdtab index.
- EXE f449 is actually fwrite(ptr,size,count,fp) and f422 fread (funcs.tsv has them swapped).
- f063 = "cornline": printf-style list line appended to a corner window; f063(0,1)/(0,0) = end list (arg2 = wait for key).
  Used here as `cornline(fmt,...)` and `cornline(NULL, wait)`.
- gv_48a4 = blind, gv_4884 = carrying a light, gv_489c = "swallowed/ special display" (redraw -> swallowed_screen), gv_48a2 = hero-glyph flag.
- DS:3628 holds the address 0xd4a8 (refresh_floor_cb), the callback show_you passes to for_each_cell (EXE e41c).
- mkobj class table DS:3410/3424 (probabilities 13,10,8,16,16,15,5,2,13,2 for ) * [ ! ? % / = " ,); per-class percent tables DS:342e,3437,3449,345b,3466,3478.
- Weapon table has 14 names (otyp 0..13); armor otyp 0 = shield, names for otyp 2..8; shield condition = low6/10 -> beat/battered/used/new.
- Food weight/nutrition table: DS:4a7a, 6-byte entries (name, weight, nutrition).

## Renames (old -> new); old names remain valid via #define in proto_m8.h
fn_bdb9->loadkeys, setworn_off->prinv, fn_c971->obj_matches, fn_cba4->obj_weight, doinv_list->listinv, fn_cdee->mkobj, fn_d163->pick_by_prob,
setup_objclass->discover_class, fn_d278->set_glyph, fn_d28b->mark_cell_dirty, fn_d304->put_map_char, fn_d41c->show_you, fn_d4a8->refresh_floor_cb,
fn_d4cf->newsym, fn_d5eb->back_to_glyph, fn_d748->show_background, fn_d791->maybe_unsee, fn_d7cb->flush_dirty.

## NEEDS-GLOBAL / defined in hack.inv.c
- `char *called_potion/called_scroll/called_wand/called_ring[18]` (DS:4b50/4c6e/4d10/4dc4) and `unsigned char objknown[20]` (DS:4de8) -- DEFINED in
  hack.inv.c, declared in proto_m8.h.  If globals.c later defines them, delete the definitions here.
- Exported read-only tables: potion_name/scroll_name/wand_name/ring_name[18] (DS:2d22/2df8/2ebc/2fcc) for callers of discover_class.
- `void cornline(const char *fmt, ...)` (EXE f063) is declared in proto_m8.h but NOT implemented anywhere yet (needs port/scr layer).

## Name mismatches / conflicts seen
- hack.mon.c defines `static int obj_weight(struct obj*)` which clashes with the non-static obj_weight in proto_m8.h (rename or delete that wrapper).
- m9 now exposes pline/ask_key/getlin/swallowed_screen; this file uses those (old fn_de64/deb9/dfe1 not used).
- hack.c-style helpers an/eos/f546/f560 are re-implemented as statics (a_an, eos, find_by_pos, unlink_node) to avoid depending on m3's `int an()`.
- for_each_cell and unsee_cell (static in hack.pri.c) are duplicated as statics in hack.inv.c.
- maybe_unsee (fd791) calls unsee_cell; show_you (fd41c) uses for_each_cell(u_pos-24, u_pos+24, refresh_floor_cb) = 3x3 neighbourhood.
- struct bill comes from proto_m9.h (field `price`); the unpaid list head is gv_477e (typed `struct obj *` in hack.h, cast here).

## Guesses
- back_to_glyph returns ' ' for cell type 0 (EXE returns an uninitialised stack word).
- shield condition index clamped to 0..3; loadkeys ignores short reads/out-of-range indices (EXE would use garbage).
