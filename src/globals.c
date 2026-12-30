/* SPDX-License-Identifier: CC-BY-NC-SA-4.0
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE and README.md. */
/* globals.c -- the global variables and data tables declared in hack.h, with the initial values taken from
 * the data segment of HACK.EXE.  Tables are byte-for-byte decoded; scalar variables are zero unless initial data was found. */
#include "hack.h"
#include "hack.cmd.h"
#include "hack.obj.h"
#include "hack.misc.h"
#include "hack.move.h"
#include "hack.inv.h"
#include "hack.pri.h"

struct cmd cmdtab[74] = {
    {"unbound", 0x00, 0x00, donocmd},
    {"n", 0x10, 0xc8, domove},
    {"ne", 0x10, 0xc9, domove},
    {"e", 0x10, 0xca, domove},
    {"se", 0x10, 0xcb, domove},
    {"s", 0x10, 0xcc, domove},
    {"sw", 0x10, 0xcd, domove},
    {"w", 0x10, 0xce, domove},
    {"nw", 0x10, 0xcf, domove},
    {"run n", 0x20, 0xc8, domove},
    {"run ne", 0x20, 0xc9, domove},
    {"run e", 0x20, 0xca, domove},
    {"run se", 0x20, 0xcb, domove},
    {"run s", 0x20, 0xcc, domove},
    {"run sw", 0x20, 0xcd, domove},
    {"run w", 0x20, 0xce, domove},
    {"run nw", 0x20, 0xcf, domove},
    {"walk n", 0x30, 0xc8, domove},
    {"walk ne", 0x30, 0xc9, domove},
    {"walk e", 0x30, 0xca, domove},
    {"walk se", 0x30, 0xcb, domove},
    {"walk s", 0x30, 0xcc, domove},
    {"walk sw", 0x30, 0xcd, domove},
    {"walk w", 0x30, 0xce, domove},
    {"walk nw", 0x30, 0xcf, domove},
    {"score", 0x00, 0x00, doscore},
    {"weapon", 0x00, 0x00, dowieldq},
    {"rings", 0x00, 0x80, dorings},
    {"list", 0x00, 0x60, dolist},
    {"save", 0x00, 0x00, dosave},
    {"small view", 0x00, 0x00, dosmallview},
    {"armor", 0x00, 0x00, doarmor},
    {"fight", 0x40, 0xd0, dofight},
    {"get", 0x00, 0x00, doget},
    {"key", 0x00, 0x00, dokey},
    {"quit", 0x00, 0x00, doquit},
    {"reprint", 0x00, 0x00, doreprint},
    {"redraw", 0x00, 0x00, doredraw},
    {"version", 0x00, 0x00, doversion},
    {"nothing", 0x00, 0x00, donull},
    {"hunger", 0x00, 0x00, dohunger},
    {"rest", 0x00, 0xc0, donull},
    {"number", 0x00, 0x40, donumber},
    {"inventory", 0x00, 0x00, doinv},
    {"up", 0x00, 0x80, doup},
    {"down", 0x00, 0x80, dodown},
    {"use", 0x00, 0xe0, douse},
    {"put on", 0x01, 0xe0, doputon},
    {"take off", 0x02, 0xe0, dotakeoff},
    {"remove", 0x00, 0x80, doremove},
    {"wear", 0x03, 0xa0, dowear},
    {"call", 0x09, 0x60, docall},
    {"drop", 0x00, 0xe0, dodrop},
    {"eat", 0x04, 0xe0, doeat},
    {"options", 0x00, 0x00, dooptions},
    {"pay", 0x00, 0xc0, dopay},
    {"drink", 0x05, 0xe0, dodrink},
    {"read", 0x06, 0xe0, doread},
    {"search", 0x00, 0xc0, dosearch},
    {"throw", 0x87, 0xf0, dothrow},
    {"view", 0x00, 0x00, doview},
    {"wield", 0x07, 0xa0, dowield},
    {"weight", 0x00, 0x00, doweight},
    {"zap", 0x08, 0xe0, dozap},
    {"describe", 0x00, 0x00, dodescribe},
    {"shell", 0x00, 0x00, doshell},
    {"move", 0x10, 0xd0, domove},
    {"walk", 0x30, 0xd0, domove},
    {"run", 0x20, 0xd0, domove},
    {"savekeys", 0x00, 0x00, dosavekeys},
    {"loadkeys", 0x00, 0x00, doloadkeys},
    {"kill", 0x50, 0xd0, dofight},
    {"help", 0x00, 0x00, dohelp},
    {"unpaid", 0x00, 0x00, dounpaid},
};

unsigned char keymap[KEYMAP_SIZE] = {
    0,0,22,35,35,0,0,0,23,73,21,17,19,39,20,0,
    36,0,37,0,0,18,38,0,0,24,0,39,0,0,0,0,
    39,65,0,0,25,40,0,0,0,26,0,0,0,0,41,0,
    42,42,42,42,42,42,42,42,42,42,34,0,44,27,45,72,
    0,0,14,0,64,46,71,0,15,28,13,9,11,0,12,0,
    47,35,48,29,49,10,30,50,0,16,0,31,0,0,0,0,
    0,0,6,51,52,53,32,33,7,43,5,1,3,0,4,54,
    55,56,57,58,59,2,60,61,62,8,63,70,0,69,0,0,
};

const char *const trapname[10] = {" trapdoor", " water trap", " sleeping gas trap", " bear trap", "n arrow trap", " dart trap", " teleportation trap", " pit", " falling rock trap", " monster trap"};
const char *const foodname[11] = {"food ration", "tripe ration", "beef jerky", "dead lizard", "steak", "orange", "apple", "pear", "banana", "spinach", "egg"};


/* ---- variables ---- */
const char * plname = "J. Random Hacker";
int room_free_area;
int mkobj_class;
struct monst * mtmp;
int hit_count;
unsigned hit_flag;
struct monst * fight_target;
int topl_col;
int dirty_lx;
int dirty_hx;
int dirty_ly;
int dirty_hy;
struct rm levl[NCELLS];
pos_t xupstair;
pos_t xdnstair;
struct monst * fmon;
struct gold * fgold;
struct trap * ftrap;
struct obj * fobj;
struct room rooms[MAXROOM];
int shop_markup;
struct room * shop_room;
struct monst * shopkeeper;
pos_t shop_door;
const char * shk_name;
const char * shk_type;
struct bill *shop_bill;
/* DS image: slot 0 = hunger (EXE 5414) due on turn 1000, slot 1 = HP regeneration (EXE 5500) due on turn 20 */
struct timer timers[NTIMER] = {{1000, gethungry, 0, 0, 0}, {20, regen_hp, 0, 0, 0}};
unsigned redraw_flags;
int topl_state;
int maze_level;
int move_flag;
int run_mode;
int moved_flag;
int opt_passgo;
int opt_clear;
int opt_take;
int opt_takeask;
int opt_list;
pos_t u_pos;
struct room * u_room;
struct obj * invent;
struct obj * uwep;
struct obj * uarm;
struct obj * uleft;
struct obj * uright;
struct obj * uarms;
struct monst * u_stuck;
int u_oldx;
int u_oldy;
int u_hp;
int u_hpmax;
int u_ac;
unsigned u_gold;
int u_lev;
int u_exp;
int u_wtcur;
int u_wtmax;
int u_lamps;
unsigned u_score_lo;
int u_score_hi;
int u_str;
int u_strmax;
int u_dmgbonus;
int u_tohit;
int u_inshop;
int u_confuse_touch;
int u_hunger_state;
int u_trap_turns;
int u_trap_is_pit;
int u_swallowed;
int u_fast;
int u_confused;
int u_invisible;
int u_blind;
int u_teleportitis;
int u_aggravate;
int u_hunger_ring;
int u_monster_creation;
int u_berserk;
int u_regeneration;
int u_searching;
int u_see_invisible;
int u_stealth;
int u_another_chance;
int u_poison_res;
int u_fire_cold_res;
int u_magic_prot;
int scr_x;
int scr_y;
int scr_lasty;
int topl_cur;
int topl_end0;
int topl_end1;
int last_key;
int dlevel = 1;
int cx;
int cy;
int u_dir;
unsigned moves;
int multi;
char linebuf[512];
int dirs[9] = {DIR_N, DIR_NE, DIR_E, DIR_SE, DIR_S, DIR_SW, DIR_W, DIR_NW, 0};
int nroom;
const char * killer;
int hack_version_major;
int hack_version_minor;
int corner_overlay;
int corner_width;
int corner_lines;
unsigned rng_seed;
int rng_acc;

/* shuffled at startup (main_loop), initialised from the EXE's data segment */
const char *potion_app_p[NOBJ] = {"ebony", "magenta", "clear", "emerald", "ruby", "swirly", "white", "yellow", "purple", "puce", "pink", "smokey", "glowing", "bubbly", "orange", "violet", "grey", "light green"};
const char *scroll_app_p[NOBJ] = {"Velox Neb", "Temov", "Garven Deh", "Zelgo Mer", "Andova Begarin", "Elam Ebow", "Kernod Wel", "Tharr", "Venzar Borgavve", "Elbib Yloh", "Verr Yed Horre", "Juyed Awk Yacc", "Hackem Muche", "Lep Gex Ven Zea", "Daiyen Fooels", "Afkpu Zejotydin", "Amgems Slak", "Orkael"};
const char *wand_app_p[NOBJ] = {"oak", "ash", "pine", "maple", "balsa", "steel", "aluminum", "iron", "brass", "silver", "copper", "ebony", "runed", "short", "curved", "marble", "ivory", "bone"};
const char *ring_app_p[NOBJ] = {"opal", "blackened", "ivory", "granite", "silver", "ruby", "jade", "diamond", "copper", "gold", "shining", "tiger eye", "agate", "moonstone", "sapphire", "pearl", "topaz", "black onix"};

unsigned char objknown[20];
char *called_potion[NOBJ], *called_scroll[NOBJ], *called_wand[NOBJ], *called_ring[NOBJ];
int u_adornment;
