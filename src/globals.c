/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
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
    {"unbound", 0, donocmd},
    {"n", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_N) | CW_RUN(RUN_MOVE), domove},
    {"ne", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_NE) | CW_RUN(RUN_MOVE), domove},
    {"e", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_E) | CW_RUN(RUN_MOVE), domove},
    {"se", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_SE) | CW_RUN(RUN_MOVE), domove},
    {"s", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_S) | CW_RUN(RUN_MOVE), domove},
    {"sw", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_SW) | CW_RUN(RUN_MOVE), domove},
    {"w", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_W) | CW_RUN(RUN_MOVE), domove},
    {"nw", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_NW) | CW_RUN(RUN_MOVE), domove},
    {"run n", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_N) | CW_RUN(RUN_RUN), domove},
    {"run ne", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_NE) | CW_RUN(RUN_RUN), domove},
    {"run e", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_E) | CW_RUN(RUN_RUN), domove},
    {"run se", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_SE) | CW_RUN(RUN_RUN), domove},
    {"run s", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_S) | CW_RUN(RUN_RUN), domove},
    {"run sw", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_SW) | CW_RUN(RUN_RUN), domove},
    {"run w", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_W) | CW_RUN(RUN_RUN), domove},
    {"run nw", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_NW) | CW_RUN(RUN_RUN), domove},
    {"walk n", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_N) | CW_RUN(RUN_WALK), domove},
    {"walk ne", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_NE) | CW_RUN(RUN_WALK), domove},
    {"walk e", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_E) | CW_RUN(RUN_WALK), domove},
    {"walk se", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_SE) | CW_RUN(RUN_WALK), domove},
    {"walk s", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_S) | CW_RUN(RUN_WALK), domove},
    {"walk sw", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_SW) | CW_RUN(RUN_WALK), domove},
    {"walk w", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_W) | CW_RUN(RUN_WALK), domove},
    {"walk nw", CW_TURN | CW_KEEPCOUNT | CW_DIR(DIDX_NW) | CW_RUN(RUN_WALK), domove},
    {"score", 0, doscore},
    {"weapon", 0, dowieldq},
    {"rings", CW_TURN, dorings},
    {"list", CW_KEEPCOUNT | CW_ASKOBJ, dolist},
    {"save", 0, dosave},
    {"small view", 0, dosmallview},
    {"armor", 0, doarmor},
    {"fight", CW_TURN | CW_KEEPCOUNT | CW_ASKDIR | CW_RUN(RUN_FIGHT), dofight},
    {"get", 0, doget},
    {"key", 0, dokey},
    {"quit", 0, doquit},
    {"reprint", 0, doreprint},
    {"redraw", 0, doredraw},
    {"version", 0, doversion},
    {"nothing", 0, donull},
    {"hunger", 0, dohunger},
    {"rest", CW_TURN | CW_KEEPCOUNT, donull},
    {"number", CW_KEEPCOUNT, donumber},
    {"inventory", 0, doinv},
    {"up", CW_TURN, doup},
    {"down", CW_TURN, dodown},
    {"use", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ, douse},
    {"put on", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_PUTON), doputon},
    {"take off", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_TAKEOFF), dotakeoff},
    {"remove", CW_TURN, doremove},
    {"wear", CW_TURN | CW_ASKOBJ | CW_CLASS(GO_WEAR), dowear},
    {"call", CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_CALL), docall},
    {"drop", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ, dodrop},
    {"eat", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_FOOD), doeat},
    {"options", 0, dooptions},
    {"pay", CW_TURN | CW_KEEPCOUNT, dopay},
    {"drink", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_POTION), dodrink},
    {"read", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_SCROLL), doread},
    {"search", CW_TURN | CW_KEEPCOUNT, dosearch},
    {"throw", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_WEAPON) | CW_ASKDIR | CW_DIRPROMPT, dothrow},
    {"view", 0, doview},
    {"wield", CW_TURN | CW_ASKOBJ | CW_CLASS(GO_WEAPON), dowield},
    {"weight", 0, doweight},
    {"zap", CW_TURN | CW_KEEPCOUNT | CW_ASKOBJ | CW_CLASS(GO_WAND), dozap},
    {"describe", 0, dodescribe},
    {"shell", 0, doshell},
    {"move", CW_TURN | CW_KEEPCOUNT | CW_ASKDIR | CW_RUN(RUN_MOVE), domove},
    {"walk", CW_TURN | CW_KEEPCOUNT | CW_ASKDIR | CW_RUN(RUN_WALK), domove},
    {"run", CW_TURN | CW_KEEPCOUNT | CW_ASKDIR | CW_RUN(RUN_RUN), domove},
    {"savekeys", 0, dosavekeys},
    {"loadkeys", 0, doloadkeys},
    {"kill", CW_TURN | CW_KEEPCOUNT | CW_ASKDIR | CW_RUN(RUN_KILL), dofight},
    {"help", 0, dohelp},
    {"unpaid", 0, dounpaid},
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
int dirty_lx = COLNO;      /* the dirty rectangle starts empty, as in the EXE's data segment: (80, -1) x (23, -1) */
int dirty_hx = -1;
int dirty_ly = ROWNO;
int dirty_hy = -1;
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
int hack_version_major = 1;      /* the version 'version' prints: 1.21, as in the EXE's data segment */
int hack_version_minor = 21;
int corner_lines;
unsigned rng_seed;
int rng_acc;

/* shuffled at startup (main_loop), initialised from the EXE's data segment */
const char *potion_app_p[NOBJ] = {"ebony", "magenta", "clear", "emerald", "ruby", "swirly", "white", "yellow", "purple", "puce", "pink", "smokey", "glowing", "bubbly", "orange", "violet", "grey", "light green"};
const char *scroll_app_p[NOBJ] = {"Velox Neb", "Temov", "Garven Deh", "Zelgo Mer", "Andova Begarin", "Elam Ebow", "Kernod Wel", "Tharr", "Venzar Borgavve", "Elbib Yloh", "Verr Yed Horre", "Juyed Awk Yacc", "Hackem Muche", "Lep Gex Ven Zea", "Daiyen Fooels", "Afkpu Zejotydin", "Amgems Slak", "Orkael"};
const char *wand_app_p[NOBJ] = {"oak", "ash", "pine", "maple", "balsa", "steel", "aluminum", "iron", "brass", "silver", "copper", "ebony", "runed", "short", "curved", "marble", "ivory", "bone"};
const char *ring_app_p[NOBJ] = {"opal", "blackened", "ivory", "granite", "silver", "ruby", "jade", "diamond", "copper", "gold", "shining", "tiger eye", "agate", "moonstone", "sapphire", "pearl", "topaz", "black onyx"};

unsigned char objknown[20];
char *called_potion[NOBJ], *called_scroll[NOBJ], *called_wand[NOBJ], *called_ring[NOBJ];
int u_adornment;
