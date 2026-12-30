/* proto_m1.h -- prototypes for module m1 (hack.cmd.c): command handlers: save, drink, read, wear/wield,
 * stairs, rings, look, eat, help, drop, inventory.
 * Owner: the m1 agent.  Real signatures; old placeholder names (fn_XXXX) are listed in
 * analysis/NOTES_m1.md.  Handlers that take an object are called by the command dispatcher
 * with the object chosen by getobj(); the others take no arguments.  All return int 0
 * (the command table casts them to int (*)()). */
#ifndef PROTO_M1_H
#define PROTO_M1_H
struct obj;
int dosave(void);                 /* 0x043c 'save': dump state to hack.sav, exit on success */
int dodrink(struct obj *obj);     /* 0x0470 'drink' (potion effects) */
void potion_heal(int extra);      /* 0x08ef was fn_08ef: healing / extra healing potion effect */
int doread(struct obj *obj);      /* 0x09ba 'read' (scroll effects) */
int dosearch(void);               /* 0x1049 'search' */
int dowear(struct obj *obj);      /* 0x106c 'wear' (armor / shield) */
int donocmd(void);                /* 0x1134 unbound key: Unknown command */
int doreprint(void);              /* 0x1163 'reprint' (pline(NULL)) */
int doversion(void);              /* 0x1170 'version' */
int donull(void);                 /* 0x1186 'nothing' / 'rest' */
int doscore(void);                /* 0x118b 'score' */
int dohunger(void);               /* 0x11a1 'hunger' */
int dowieldq(void);               /* 0x1216 'weapon': show wielded weapon */
int donumber(void);               /* 0x1236 'number': digit typed = repeat count */
int dodown(void);                 /* 0x1253 'down' */
int dorings(void);                /* 0x12be 'rings' */
int doup(void);                   /* 0x12f9 'up' */
int douse(struct obj *obj);       /* 0x1374 'use': dispatch on object class */
int dolock(struct obj *key);      /* 0x14cf lock/unlock a door with a key */
int dolist(struct obj *obj);      /* 0x15f7 'list' (print one inventory line) */
int dotakeoff(struct obj *obj);   /* 0x1604 'take off' (ring) */
int doputon(struct obj *obj);     /* 0x1660 'put on' (ring) */
int doremove(void);               /* 0x17f4 'remove' (body armor) */
int dosmallview(void);            /* 0x186a 'small view': what is here */
int doview(void);                 /* 0x187c 'view': what is in sight */
/* 0x188f fn_188f -> static pos_is_you;  0x18ac fn_18ac -> static pos_in_view */
int dofight(void);                /* 0x18d1 'fight'/'kill' */
void dolook(int (*pred)(pos_t), int wait);   /* 0x193e list everything at positions satisfying pred */
void dodescribe_under(pos_t p);   /* 0x1b82 park the cursor on a described thing and wait */
int dodescribe(void);             /* 0x1bd6 'describe' (discoveries) */
int doeat(struct obj *obj);       /* 0x1ca4 'eat' */
int dowield(struct obj *obj);     /* 0x1e7f 'wield' */
int dozap(struct obj *obj);       /* 0x1ed8 'zap' */
void douse_tool(struct obj *obj); /* 0x233b was fn_233b: sphere/mirror/cross/tinderbox/lantern/torch/flask */
int dohelp(void);                 /* 0x2668 'help' */
int doget(void);                  /* 0x270a 'get' */
int doweight(void);               /* 0x2728 'weight' */
int doinv(void);                  /* 0x273e 'inventory' */
int dounpaid(void);               /* 0x2772 'unpaid' */
int dodrop(struct obj *obj);      /* 0x27a4 'drop' */
int dooptions(void);              /* 0x297e 'options' */
int doarmor(void);                /* 0x2998 'armor' */
void losestr(int n);              /* 0x29d3 was fn_29d3: lose n strength (n<0 gain; 0 = slow-poison death) */
void prinv_wearing(struct obj *obj); /* 0x2a15 was fn_2a15: "You were wearing (x) <obj>." */
/* legacy names still used by older code in other modules */
int port_savegame(void);           /* EXE f5a4: write hack.sav (hack.save.c); 0 = success */
#endif
