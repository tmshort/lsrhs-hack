# NOTES_m6 (src/hack.mattk.c, EXE 0x9049-0xa665)

All 52 functions reconstructed (47 attk_tab entries + 5 shared helpers). Old placeholder names are `#define`d to the new
names in hack.mattk.h (hack.mon.c's attk_fn_table keeps working). `mattk_fn_from_code(code)` / `mattk_hook_of(m)` give a handler from an
attk_tab word / a monster.

## Names (EXE -> function)
9049 pickpocket_init, 9069 steal_gold_effect, 9112 acid_blob_hook, 9200 evil_eye_hook, 92bf purr_paralyze_effect, 9305 orc_archer_hook,
933d yellow_light_effect, 938f weaken_effect, 93da steal_object_effect, 9421 stalactoid_hook, 94fc shock_effect, 953d blob_split_hook,
959c digest_effect, 95b2 swallow_effect, 95c0 centaur_hook, 95cd cockatrice_self_stone, 9600 cockatrice_touch_effect, 96c1 ghost_hook,
979f touch_paralyze_effect, 97ec bee_sting_effect, 980d viper_bite_effect, 982e ice_ball_explode_effect, 98b9 crush_effect, 98e4 grab_effect,
9925 rust_effect, 9947 teleporter_hook, 99a9 level_change_effect, 99c4 mimic_hook, 9a46 xerp_hook, 9a66 phase_shifter_hook, 9b16 vampire_hook,
9b6f drain_level_effect, 9b8f chameleon_hook, 9bdd dragon_hook, 9c2d energar_hook, 9cb5 shock_paralyze_effect, 9cef floor_fiend_hook,
9d49 engulf_effect, 9d51 argus_hook, 9e42 worm_hook, 9e84 swallow_effect2, 9e92 demon_hook, 9ec3 vampire_bat_hook, 9f46 bite_hold_effect,
9f8d shopkeeper_hook, a15b guard_hook, a1b0 entangle_effect, a478 give_object_hook (static give_random_object).
Static: a1d5 archer_hook, a448 engulf_you, a478 give_random_object, a4a7 maybe_summon_clone, a4f9 place_hidden_mimic.
Monster owner of each hook = monster whose attk-2 word is the function (see mon[] table); effects (no `when`) are referenced from attack lists.

## Facts
- Hook selector `when`: 0 per turn, 1 you bump/hit it (mflags 8), 2 creation (0x10), 3 while it holds you (0x20), 4 broadcast (0x40), 5 goal (0x80).
- Ray types (fn_88de arg -> buzz type): 0 magic missile, 1 fire, 2 sleep, 3 cold, 4 death, 5 lightning (table DS:0ac8).
  **m5's `m_throw(const char *msg)` is mis-typed: its parameter is this int ray type** (forwarded to buzz(type,...)). I reimplemented it locally (m6_zap_ray)
  calling bhit/buzz; m5 should change the prototype to `void m_throw(int raytype)`. Callers: xerp(0), shopkeeper(4), guard(0), dragon(1), energar(5).
- Weapon-name table DS:3108 (otyp 0..13): arrow, sling bullet, crossbow bolt, dart, mace, axe, flail, long sword, two handed sword, dagger, spear, bow, sling, crossbow.
  The archer's bow is otyp 11 (ofl 1), arrows otyp 0 (ofl 5) -- from the 8-byte templates DS:1b68/1b70.
- Floor-object list is DS:4608 (hack.h `fgold`), gold list DS:4604 (`fobj`): swapped in hack.h (same as NOTES_m5).
- DS:4778 is a cell position (shop door), not a monster pointer: shopkeeper_hook uses it; glyph 0xb0 = door. NEEDS-GLOBAL: `pos_t shk_pos` DS:4778 (extern in hack.mattk.h).
- gv aliases: 489e slow timer flag, 48a0 confusion timer flag, 48a2 invisible, 48b4 see invisible, 48ba poison res (GUESS), 48bc cold res, 48be sleep/paralysis res (GUESS),
  488a Str, 4850 run mode, 489c swallowed flag.
- argus_hook(0): `nomul(rn1(20,20))` is POSITIVE in the EXE (probably a bug in the original; kept).
- drain_level_effect (9b6f) does `u_hp -= 4` without setting the redraw flag (as in the EXE).
- place_hidden_mimic quirks kept: door index is rn2(count-1) (last door never chosen); a room with no doors reads w[-1]=hy and calls rn2(-1) as the EXE did.
- steal_gold_effect: score long-compare `if (score > amount) score -= amount` (helper f819 = signed long compare).
- mflags &= ~8 (hook 1 fired once) for stalactoid, mimic, floor fiend.

## NEEDS-GLOBAL / requests
- `pos_t shk_pos` DS:4778 (see above).
- hack.h: struct monst.mw1e should be `struct obj *` (I use m5's mon_loot_get/set meanwhile; a1d5/a478/9d51 push/pop the monster's pack).
- hack.h: fobj/fgold swapped (I use casts through macros FLOOR_OBJ_HEAD / GOLD_LIST_HEAD).

## Dependencies on other modules (current names; wrappers `m6_*` at the top of hack.mattk.c)
m3: fn_4bf9 (nomul), fn_4d75 (line-up direction), monnam, pline, poisoned, unblind, start_timer, rust, goto_level_msg, getdirkey (f5222 = split one object off a stack),
fn_29d3 (str change; also passed to start_timer as callback). m8: fn_d748, fn_d278, fn_cdee (mkobj; new object is linked at head of floor-object list).
m2: bhit, buzz, killed, obj_enchant_minus, mhitu_roll. m4: addobj, dist_manhattan. m5: rloc, mnexto, mon_display, delmon, newcham, makemon, steal,
m_goal, gold_goal, justswld, youswld, mon_loot_get/set.
