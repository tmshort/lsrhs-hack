# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE and README.md.
# Makefile for the HACK.EXE reconstruction (portable C99; macOS, Linux, BSD)
#   make              build ./hack
#   make asan         build ./hack_asan with AddressSanitizer + UBSan
#   make fuzz         build ./hack_fuzz (sanitizers + test hooks);  make levtest = level generator stress test
#   make play         run the game in ./play (data files copied from data/)
#   make OBJDIR=obj2 BIN=hack2   build into a separate place (does not touch ./hack)
CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -g -Wall -Wextra
# Header discipline: a non-static function or variable needs a prior declaration (in a header), and
# definitions must use prototypes.  -Wmissing-variable-declarations is clang (and gcc 14+) only.
STRICT  := -Wmissing-prototypes -Wstrict-prototypes -Wold-style-definition
STRICT  += $(shell $(CC) -Wmissing-variable-declarations -fsyntax-only -x c /dev/null >/dev/null 2>&1 && echo -Wmissing-variable-declarations)
override CFLAGS += -fno-common $(STRICT) -Isrc -DHACK_DATADIR='"$(CURDIR)/data"'
LDLIBS  ?=
OBJDIR  ?= obj
BIN     ?= hack
SRCS    := globals port hack.cmd hack.obj hack.misc hack.lev hack.mon hack.mattk hack.move hack.inv hack.pri hack.save
OBJS    := $(addprefix $(OBJDIR)/,$(addsuffix .o,$(SRCS)))
HDRS    := $(wildcard src/*.h)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

$(OBJDIR)/%.o: src/%.c $(HDRS)
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) -c -o $@ $<

play: hack
	@mkdir -p play && cp -n data/moves play/ 2>/dev/null; HACKDIR=$(CURDIR)/play ./hack

# stress-test the level generator (needs sanitizers to be useful):  make levtest
# sanitizer build with test hooks (HACK_FUZZ_LEVEL, HACK_FUZZ_HP): ./hack_fuzz
fuzz:
	$(MAKE) OBJDIR=obj_fuzz BIN=hack_fuzz CFLAGS="-std=c99 -O1 -g -Wall -Wextra -DHACK_FUZZ -fsanitize=address,undefined -fno-omit-frame-pointer" hack_fuzz

levtest:
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc -Dmain=game_main \
	    -o levtest tools/levtest.c $(addprefix src/,$(addsuffix .c,$(SRCS)))
	ASAN_OPTIONS=detect_leaks=0 ./levtest

# build with the HACK_DOSTIME test hook for comparison against HACK.EXE: ./hack_test
testbin:
	$(MAKE) OBJDIR=obj_test BIN=hack_test CFLAGS="-std=c99 -O1 -g -Wall -Wextra -DHACK_TESTHOOKS" hack_test

asan:
	$(MAKE) OBJDIR=obj_asan BIN=hack_asan CFLAGS="-std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer" hack_asan

clean:
	rm -rf obj obj_asan obj2 obj_fuzz obj_test hack hack2 hack_fuzz hack_asan hack_test levtest levtest.dSYM
.PHONY: clean asan play levtest fuzz testbin
