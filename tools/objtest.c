/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* objtest.c -- checks that the object type names (PO_*, SC_*, WA_*, RG_*, WP_*, AR_*, TL_*, FD_*, KY_* in hack.h) are
 * the types the game prints for those numbers: each object is described with objnam() and the description must
 * end with the expected words.  Build and run: make objtest (hack.lev.c's main is renamed). */
#include <stdio.h>
#include <string.h>
#include "hack.h"
#include "hack.inv.h"
#undef main            /* the Makefile renamed the game's main() to game_main for this build */

struct tcase { char olet; int otyp; const char *words; };

#define T(olet, otyp, words) { olet, otyp, words }
static const struct tcase cases[] = {
    T('!', PO_RESTORE_STRENGTH, "potion of restore strength"), T('!', PO_ALCOHOL, "potion of alcohol"),
    T('!', PO_SECOND_SIGHT, "potion of second sight"), T('!', PO_FORGETFULNESS, "potion of forgetfulness"),
    T('!', PO_EXTRA_HIT_POINTS, "potion of extra hit points"), T('!', PO_INVISIBILITY, "potion of invisibility"),
    T('!', PO_FRUIT_JUICE, "potion of fruit juice"), T('!', PO_HEALING, "potion of healing"),
    T('!', PO_PARALYSIS, "potion of paralysis"), T('!', PO_MONSTER_DETECTION, "potion of monster detection"),
    T('!', PO_OBJECT_DETECTION, "potion of object detection"), T('!', PO_POISON, "potion of poison"),
    T('!', PO_CONFUSION, "potion of confusion"), T('!', PO_GAIN_STRENGTH, "potion of gain strength"),
    T('!', PO_SPEED, "potion of speed"), T('!', PO_BLINDNESS, "potion of blindness"),
    T('!', PO_GAIN_LEVEL, "potion of gain level"), T('!', PO_EXTRA_HEALING, "potion of extra healing"),
    T('?', SC_ENCHANT_ARMOR, "scroll of enchant armor"), T('?', SC_CONFUSE_MONSTER, "scroll of confuse monster"),
    T('?', SC_DESTROY_MONSTERS, "scroll of destroy monsters"), T('?', SC_SCARE_MONSTERS, "scroll of scare monsters"),
    T('?', SC_RESURRECTION, "scroll of resurrection"), T('?', SC_REMOVE_CURSE, "scroll of remove curse"),
    T('?', SC_ENCHANT_WEAPON, "scroll of enchant weapon"), T('?', SC_CREATE_MONSTER, "scroll of create monster"),
    T('?', SC_DAMAGE_WEAPON, "scroll of damage weapon"), T('?', SC_RUST_ARMOR, "scroll of rust armor"),
    T('?', SC_GENOCIDE, "scroll of genocide"), T('?', SC_LIGHT, "scroll of light"),
    T('?', SC_TELEPORTATION, "scroll of teleportation"), T('?', SC_GOLD_DETECTION, "scroll of gold detection"),
    T('?', SC_IDENTIFY, "scroll of identify"), T('?', SC_MAGIC_MAPPING, "scroll of magic mapping"),
    T('?', SC_FIRE, "scroll of fire"), T('?', SC_CHARGE_WAND, "scroll of charge wand"),
    T('/', WA_LIGHT, "wand of light"), T('/', WA_TRAP_DETECTION, "wand of trap detection"),
    T('/', WA_CREATE_MONSTER, "wand of create monster"), T('/', WA_WONDER, "wand of wonder"),
    T('/', WA_DIGGING, "wand of digging"), T('/', WA_STRIKING, "wand of striking"),
    T('/', WA_SLOW_MONSTER, "wand of slow monster"), T('/', WA_SPEED_MONSTER, "wand of speed monster"),
    T('/', WA_FRIGHTEN_MONSTER, "wand of frighten monster"), T('/', WA_CANCELATION, "wand of cancelation"),
    T('/', WA_TELEPORT_MONSTER, "wand of teleport monster"), T('/', WA_MONSTER_INVISIBILITY, "wand of monster invisibility"),
    T('/', WA_POLYMORPH, "wand of polymorph"), T('/', WA_MAGIC_MISSILE, "wand of magic missile"),
    T('/', WA_FIRE, "wand of fire"), T('/', WA_SLEEP, "wand of sleep"), T('/', WA_COLD, "wand of cold"),
    T('/', WA_DEATH, "wand of death"),
    T('=', RG_TELEPORTATION, "ring of teleportation"), T('=', RG_AGGRAVATE_MONSTER, "ring of aggravate monster"),
    T('=', RG_HUNGER, "ring of hunger"), T('=', RG_MONSTER_CREATION, "ring of monster creation"),
    T('=', RG_BERZERKING, "ring of berzerking"), T('=', RG_REGENERATION, "ring of regeneration"),
    T('=', RG_SEARCHING, "ring of searching"), T('=', RG_SEE_INVISIBLE, "ring of see invisible"),
    T('=', RG_STEALTH, "ring of stealth"), T('=', RG_ANOTHER_CHANCE, "ring of another chance"),
    T('=', RG_POISON_RESISTANCE, "ring of poison resistance"), T('=', RG_FIRE_AND_COLD_RESISTANCE, "ring of fire and cold resistance"),
    T('=', RG_PROTECTION_FROM_MAGIC, "ring of protection from magic"), T('=', RG_ADORNMENT, "ring of adornment"),
    T('=', RG_GAIN_STRENGTH, "ring of gain strength"), T('=', RG_INCREASE_DAMAGE, "ring of increase damage"),
    T('=', RG_PROTECTION, "ring of protection"), T('=', RG_INCREASE_HIT_POINTS, "ring of increase hit points"),
    T(')', WP_ARROW, "arrow"), T(')', WP_SLING_BULLET, "sling bullet"), T(')', WP_CROSSBOW_BOLT, "crossbow bolt"),
    T(')', WP_DART, "dart"), T(')', WP_MACE, "mace"), T(')', WP_AXE, "axe"), T(')', WP_FLAIL, "flail"),
    T(')', WP_LONG_SWORD, "long sword"), T(')', WP_TWO_HANDED_SWORD, "two handed sword"), T(')', WP_DAGGER, "dagger"),
    T(')', WP_SPEAR, "spear"), T(')', WP_BOW, "bow"), T(')', WP_SLING, "sling"), T(')', WP_CROSSBOW, "crossbow"),
    T('[', AR_SHIELD, "shield"), T('[', AR_LEATHER, "leather armor"), T('[', AR_RING, "ring armor"),
    T('[', AR_SCALE, "scale armor"), T('[', AR_CHAIN, "chain armor"), T('[', AR_SPLINT, "splint armor"),
    T('[', AR_PLATE, "plate armor"), T('[', AR_ELFIN_CHAIN, "elfin chain armor"),
    T('"', TL_SPHERE, "sphere of power"), T('"', TL_MIRROR, "mirror"), T('"', TL_CROSS, "cross"),
    T('"', TL_TINDERBOX, "tinderbox"), T('"', TL_LANTERN, "lantern"), T('"', TL_TORCH, "torch"),
    T('"', TL_OIL, "flask of oil"),
    T('%', FD_RATION, "food ration"), T('%', FD_TRIPE, "tripe ration"), T('%', FD_JERKY, "beef jerky"),
    T('%', FD_LIZARD, "dead lizard"), T('%', FD_STEAK, "steak"), T('%', FD_ORANGE, "orange"),
    T('%', FD_APPLE, "apple"), T('%', FD_PEAR, "pear"), T('%', FD_BANANA, "banana"), T('%', FD_SPINACH, "spinach"),
    T('%', FD_EGG, "egg"),
};

/* does the description end with the words, as a whole phrase ("... a +0 sling." but not "... sling bullet.")? */
static int ends_with_words(const char *desc, const char *words)
{
    size_t n = strlen(desc), w = strlen(words);
    const char *tail;
    if (n > 0 && desc[n - 1] == '.')
        n--;                                     /* the description ends with a full stop */
    if (n >= 1 && desc[n - 1] == 's' && n > w && (n - 1) >= w && strncmp(desc + n - 1 - w, words, w) == 0
        && (n - 1 == w || desc[n - 2 - w] == ' '))
        return 1;                                /* a plural: "2 darts" */
    if (n < w)
        return 0;
    tail = desc + n - w;
    return strncmp(tail, words, w) == 0 && (n == w || tail[-1] == ' ');
}

int main(void)
{
    size_t i;
    int bad = 0;
    for (i = 0; i < sizeof objknown; i++)
        objknown[i] = 0x0f;                       /* every potion, scroll, wand and ring is identified */
    u_blind = 0;
    u_lamps = 0;
    levl[u_pos].fl |= CF_LIT;                     /* the hero stands on a lit cell: objects are seen, not felt */
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        struct obj o;
        char buf[256];
        memset(&o, 0, sizeof o);
        o.olet = cases[i].olet;
        o.otyp = (unsigned char)cases[i].otyp;
        o.ofl = 1;                                /* one of it, not enchanted */
        objnam(&o, buf);
        {
            char *note = strstr(buf, "  (");     /* "  (0 parts full.)", "  (Lit.)": a note after the description */
            if (note != NULL)
                *note = '\0';
        }
        if (!ends_with_words(buf, cases[i].words)) {
            printf("MISMATCH: olet '%c' otyp %d is described as \"%s\", expected it to end with \"%s\"\n",
                   cases[i].olet, cases[i].otyp, buf, cases[i].words);
            bad++;
        }
    }
    printf("%d object types checked, %d mismatches\n", (int)(sizeof cases / sizeof cases[0]), bad);
    return bad != 0;
}
