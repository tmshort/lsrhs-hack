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

/* DS:1fa4.. words.  Entries that equal a code offset of a known function are listed in the comment. */
const unsigned short attk_tab[ATTK_TAB_LEN] = {
    0xb839, 0xb93c, 0xba2e, 0xb492, 0x0014, 0x0016, 0x0018, 0x0012,
    0x0014, 0x9049, 0x0115, 0x9069, 0x0013, 0x9112, 0x0000, 0x9200,
    0x0000, 0x0113, 0x92bf, 0x0016, 0x9305, 0x0018, 0x933d, 0x0000,
    0x0096, 0x0016, 0x0116, 0x938f, 0x0016, 0xa478, 0x0114, 0x93da,
    0x9421, 0x0026, 0x0093, 0x0291, 0x1211, 0x94fc, 0x953d, 0x0018,
    0x959c, 0x0114, 0x95b2, 0x0034, 0x95c0, 0x0096, 0x0016, 0x95cd,
    0x0113, 0x9600, 0x96c1, 0x0124, 0x979f, 0x0098, 0x0293, 0x0c13,
    0x0094, 0x0014, 0x00b4, 0x0114, 0x97ec, 0x0116, 0x980d, 0x982e,
    0x0000, 0x98b9, 0x00a6, 0x0296, 0x1416, 0x98e4, 0x0281, 0x0281,
    0x1201, 0x9925, 0x0098, 0x0098, 0x0014, 0x9947, 0x0018, 0x0116,
    0x99a9, 0x0096, 0x0016, 0x0294, 0x0294, 0x0294, 0x0294, 0x0294,
    0x101c, 0xa1b0, 0x0036, 0x99c4, 0x0034, 0x0028, 0xa478, 0x00a6,
    0x0096, 0x0016, 0x001a, 0x9a46, 0x0024, 0x9a66, 0x0044, 0x0098,
    0x0098, 0x0098, 0x0098, 0x0098, 0x0098, 0x0098, 0x0098, 0x0018,
    0x9b16, 0x0116, 0x9b6f, 0x0037, 0x00a8, 0x0028, 0x0036, 0x9b8f,
    0x0042, 0x9bdd, 0x00b8, 0x0098, 0x0018, 0x9c2d, 0x0136, 0x9cb5,
    0x9cef, 0x0138, 0x9d49, 0x004a, 0x9d51, 0x00aa, 0x00a6, 0x0026,
    0x9e42, 0x013a, 0x9e84, 0x9e92, 0x0094, 0x00a6, 0x00a6, 0x0094,
    0x0014, 0x9ec3, 0x0116, 0x9f46, 0x9f8d, 0x002c, 0xa15b, 0x001a,
};

struct permonst mon[8][7] = {
  {
    {"bat", 0x62, 0, 40,0,2,0,0, 0x1fac, 0x2800, 1},  /* 'b' */
    {"lizard", 0x6c, 1, 12,0,5,0,0, 0x1fae, 0x2801, 2},  /* 'l' */
    {"goblin", 0x67, 1, 13,0,4,0,0, 0x1fb0, 0x2802, 2},  /* 'g' */
    {"jackal", 0x6a, 0, 20,0,3,0,0, 0x1fb2, 0x2801, 1},  /* 'j' */
    {"kobold", 0x6b, 1, 8,0,3,0,0, 0x1fb4, 0x2801, 1},  /* 'k' */
    {"pickpocket", 0x70, 1, 25,0,2,0,0, 0x1fb8, 0x2812, 2},  /* 'p' */
    {"giant rat", 0x72, 0, 20,0,3,0,0, 0x1fbc, 0x2801, 1},  /* 'r' */
  },
  {
    {"acid blob", 0x61, 2, 3,0,2,0,0, 0x1fc0, 0x2808, 13},  /* 'a' */
    {"evil eye", 0x65, 2, 1,0,1,0,0, 0x1fc4, 0x2844, 5},  /* 'e' */
    {"hurkle", 0x68, 2, 8,0,4,0,0, 0x1fc6, 0x2800, 5},  /* 'h' */
    {"neevil", 0x6e, 2, 10,0,8,0,0, 0x1fca, 0x0002, 15},  /* 'n' */
    {"orc", 0x6f, 2, 14,0,4,0,0, 0x1fce, 0x2896, 5},  /* 'o' */
    {"yellow light", 0x79, 3, 22,0,10,0,0, 0x1fd2, 0x2808, 24},  /* 'y' */
    {"zombie", 0x7a, 2, 10,0,2,0,0, 0x1fd4, 0xa000, 5},  /* 'z' */
  },
  {
    {"giant ant", 0x41, 3, 28,0,7,0,0, 0x1fd8, 0x2801, 22},  /* 'A' */
    {"fog cloud", 0x66, 3, 8,0,10,0,0, 0x1fdc, 0x0400, 24},  /* 'f' */
    {"robber", 0x52, 3, 21,0,1,0,0, 0x1fe0, 0x2812, 10},  /* 'R' */
    {"stalactoid", 0x73, 3, 1,0,7,0,0, 0x1fe6, 0x1418, 10},  /* 's' */
    {"queevolt", 0x71, 3, 23,0,7,0,0, 0x1fe8, 0x0902, 10},  /* 'q' */
    {"quivering blob", 0x51, 3, 1,0,2,0,0, 0x1ff2, 0x2808, 10},  /* 'Q' */
    {"grabber", 0x47, 3, 1,0,3,0,0, 0x1ff6, 0x2820, 10},  /* 'G' */
  },
  {
    {"nepto", 0x4e, 4, 10,0,6,0,0, 0x1ffa, 0x6801, 17},  /* 'N' */
    {"centaur", 0x63, 4, 30,0,6,0,0, 0x1ffe, 0x6816, 17},  /* 'c' */
    {"cockatrice", 0x43, 4, 12,0,4,0,0, 0x2004, 0x6842, 33},  /* 'C' */
    {"ghost", 0x27, 4, 6,0,2,0,0, 0x200a, 0xa004, 17},  /* ''' */
    {"jaguar", 0x4a, 4, 26,0,4,0,0, 0x200e, 0x2801, 17},  /* 'J' */
    {"killer bee", 0x4b, 4, 6,0,6,0,0, 0x2018, 0x2800, 17},  /* 'K' */
    {"viper", 0x76, 4, 28,0,7,0,0, 0x201e, 0x6800, 17},  /* 'v' */
  },
  {
    {"ice ball", 0x69, 2, 21,0,6,0,0, 0x2024, 0x3008, 50},  /* 'i' */
    {"giant bear", 0x42, 5, 20,0,5,0,0, 0x2028, 0x6821, 26},  /* 'B' */
    {"oxidizer", 0x4f, 5, 33,0,7,0,0, 0x2030, 0x2803, 46},  /* 'O' */
    {"unox", 0x75, 5, 20,0,7,0,0, 0x2038, 0x6901, 46},  /* 'u' */
    {"teleporter", 0x74, 5, 3,0,5,0,0, 0x2040, 0x2806, 26},  /* 't' */
    {"wraith", 0x77, 5, 19,0,5,0,0, 0x2042, 0xa000, 46},  /* 'w' */
    {"snowman", 0x53, 5, 22,0,4,0,0, 0x2046, 0x7001, 26},  /* 'S' */
  },
  {
    {"octopus", 0x30, 6, 27,0,6,0,0, 0x204a, 0x6800, 37},  /* '0' */
    {"xyloman", 0x78, 6, 35,0,6,0,0, 0x2058, 0x7402, 37},  /* 'x' */
    {"faker", 0x46, 7, 3,0,3,0,0, 0x205c, 0x2818, 100},  /* 'F' */
    {"minotaur", 0x6d, 6, 20,0,4,0,0, 0x205e, 0x6800, 37},  /* 'm' */
    {"troll", 0x54, 7, 20,0,6,0,0, 0x2062, 0x6812, 128},  /* 'T' */
    {"ugod", 0x55, 6, 18,0,5,0,0, 0x2068, 0x2b02, 37},  /* 'U' */
    {"xerp", 0x58, 7, 6,0,7,0,0, 0x206c, 0x2906, 100},  /* 'X' */
  },
  {
    {"phase shifter", 0x50, 8, 20,0,7,0,0, 0x2070, 0x2814, 147},  /* 'P' */
    {"hydra", 0x48, 9, 6,0,8,0,0, 0x2072, 0x2800, 178},  /* 'H' */
    {"vampire", 0x56, 8, 20,0,9,0,0, 0x2086, 0xa014, 239},  /* 'V' */
    {"wumpus", 0x57, 8, 3,0,8,0,0, 0x208a, 0x6800, 125},  /* 'W' */
    {"rock lobster", 0x4c, 8, 20,0,12,0,0, 0x208c, 0x4002, 165},  /* 'L' */
    {"zelomp", 0x5a, 9, 8,0,7,0,0, 0x2090, 0x2800, 132},  /* 'Z' */
    {"chameleon", 0x3a, 6, 5,0,4,0,0, 0x2094, 0x2810, 61},  /* ':' */
  },
  {
    {"dragon", 0x44, 10, 9,0,11,0,0, 0x2098, 0x4c94, 307},  /* 'D' */
    {"energar", 0x45, 10, 20,0,7,0,0, 0x20a0, 0x7c0e, 511},  /* 'E' */
    {"floor fiend", 0x3b, 10, 3,0,7,0,0, 0x20a6, 0x5438, 370},  /* ';' */
    {"landshark", 0x26, 11, 8,0,10,0,0, 0x20aa, 0x6800, 230},  /* '&' */
    {"argus", 0x7d, 10, 25,0,9,0,0, 0x20ae, 0x5816, 532},  /* '}' */
    {"mega-worm", 0x4d, 15, 9,0,4,0,0, 0x20b6, 0x6820, 486},  /* 'M' */
    {"demon", 0x64, 10, 9,0,14,0,0, 0x20bc, 0x5414, 313},  /* 'd' */
  },
};

struct permonst mon_extra[3] = {
    {"vampire bat", 0x62, 8, 40,0,9,0,0, 0x20c8, 0xa024, 127},
    {"shopkeep", 0x01, 14, 36,0,22,0,0, 0x20ce, 0x0394, 573},
    {"guard", 0x01, 15, 20,0,12,0,0, 0x20d2, 0x1414, 294},
};

struct cmd cmdtab[74] = {
    {"unbound", 0x00, 0x00, CMD_FN(donocmd)},
    {"n", 0x10, 0xc8, CMD_FN(domove)},
    {"ne", 0x10, 0xc9, CMD_FN(domove)},
    {"e", 0x10, 0xca, CMD_FN(domove)},
    {"se", 0x10, 0xcb, CMD_FN(domove)},
    {"s", 0x10, 0xcc, CMD_FN(domove)},
    {"sw", 0x10, 0xcd, CMD_FN(domove)},
    {"w", 0x10, 0xce, CMD_FN(domove)},
    {"nw", 0x10, 0xcf, CMD_FN(domove)},
    {"run n", 0x20, 0xc8, CMD_FN(domove)},
    {"run ne", 0x20, 0xc9, CMD_FN(domove)},
    {"run e", 0x20, 0xca, CMD_FN(domove)},
    {"run se", 0x20, 0xcb, CMD_FN(domove)},
    {"run s", 0x20, 0xcc, CMD_FN(domove)},
    {"run sw", 0x20, 0xcd, CMD_FN(domove)},
    {"run w", 0x20, 0xce, CMD_FN(domove)},
    {"run nw", 0x20, 0xcf, CMD_FN(domove)},
    {"walk n", 0x30, 0xc8, CMD_FN(domove)},
    {"walk ne", 0x30, 0xc9, CMD_FN(domove)},
    {"walk e", 0x30, 0xca, CMD_FN(domove)},
    {"walk se", 0x30, 0xcb, CMD_FN(domove)},
    {"walk s", 0x30, 0xcc, CMD_FN(domove)},
    {"walk sw", 0x30, 0xcd, CMD_FN(domove)},
    {"walk w", 0x30, 0xce, CMD_FN(domove)},
    {"walk nw", 0x30, 0xcf, CMD_FN(domove)},
    {"score", 0x00, 0x00, CMD_FN(doscore)},
    {"weapon", 0x00, 0x00, CMD_FN(dowieldq)},
    {"rings", 0x00, 0x80, CMD_FN(dorings)},
    {"list", 0x00, 0x60, CMD_FN(dolist)},
    {"save", 0x00, 0x00, CMD_FN(dosave)},
    {"small view", 0x00, 0x00, CMD_FN(dosmallview)},
    {"armor", 0x00, 0x00, CMD_FN(doarmor)},
    {"fight", 0x40, 0xd0, CMD_FN(dofight)},
    {"get", 0x00, 0x00, CMD_FN(doget)},
    {"key", 0x00, 0x00, CMD_FN(dokey)},
    {"quit", 0x00, 0x00, CMD_FN(doquit)},
    {"reprint", 0x00, 0x00, CMD_FN(doreprint)},
    {"redraw", 0x00, 0x00, CMD_FN(doredraw)},
    {"version", 0x00, 0x00, CMD_FN(doversion)},
    {"nothing", 0x00, 0x00, CMD_FN(donull)},
    {"hunger", 0x00, 0x00, CMD_FN(dohunger)},
    {"rest", 0x00, 0xc0, CMD_FN(donull)},
    {"number", 0x00, 0x40, CMD_FN(donumber)},
    {"inventory", 0x00, 0x00, CMD_FN(doinv)},
    {"up", 0x00, 0x80, CMD_FN(doup)},
    {"down", 0x00, 0x80, CMD_FN(dodown)},
    {"use", 0x00, 0xe0, CMD_FN(douse)},
    {"put on", 0x01, 0xe0, CMD_FN(doputon)},
    {"take off", 0x02, 0xe0, CMD_FN(dotakeoff)},
    {"remove", 0x00, 0x80, CMD_FN(doremove)},
    {"wear", 0x03, 0xa0, CMD_FN(dowear)},
    {"call", 0x09, 0x60, CMD_FN(docall)},
    {"drop", 0x00, 0xe0, CMD_FN(dodrop)},
    {"eat", 0x04, 0xe0, CMD_FN(doeat)},
    {"options", 0x00, 0x00, CMD_FN(dooptions)},
    {"pay", 0x00, 0xc0, CMD_FN(dopay)},
    {"drink", 0x05, 0xe0, CMD_FN(dodrink)},
    {"read", 0x06, 0xe0, CMD_FN(doread)},
    {"search", 0x00, 0xc0, CMD_FN(dosearch)},
    {"throw", 0x87, 0xf0, CMD_FN(dothrow)},
    {"view", 0x00, 0x00, CMD_FN(doview)},
    {"wield", 0x07, 0xa0, CMD_FN(dowield)},
    {"weight", 0x00, 0x00, CMD_FN(doweight)},
    {"zap", 0x08, 0xe0, CMD_FN(dozap)},
    {"describe", 0x00, 0x00, CMD_FN(dodescribe)},
    {"shell", 0x00, 0x00, CMD_FN(doshell)},
    {"move", 0x10, 0xd0, CMD_FN(domove)},
    {"walk", 0x30, 0xd0, CMD_FN(domove)},
    {"run", 0x20, 0xd0, CMD_FN(domove)},
    {"savekeys", 0x00, 0x00, CMD_FN(dosavekeys)},
    {"loadkeys", 0x00, 0x00, CMD_FN(doloadkeys)},
    {"kill", 0x50, 0xd0, CMD_FN(dofight)},
    {"help", 0x00, 0x00, CMD_FN(dohelp)},
    {"unpaid", 0x00, 0x00, CMD_FN(dounpaid)},
};

unsigned char keymap[128] = {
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
struct gen * fgold;
struct gen * ftrap;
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
void gethungry(void);
void regen_hp(void);
struct timer timers[NTIMER] = {{1000, (timer_fn_t)gethungry, 0, 0, 0}, {20, (timer_fn_t)regen_hp, 0, 0, 0}};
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
int dirs[9] = {-1,22,23,24,1,-22,-23,-24,0};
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
