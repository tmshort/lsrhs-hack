# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
# Makefile for the HACK.EXE reconstruction (portable C99; macOS, Linux, BSD)
#   make              build ./hack
#   make asan         build ./hack_asan with AddressSanitizer + UBSan
#   make fuzz         build ./hack_fuzz (sanitizers + test hooks);  make levtest = level generator stress test
#   make play         run the game in ./play (data files copied from data/)
#   make warn         compile every file with (almost) every warning, as errors; make analyze = clang static analyzer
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

.DEFAULT_GOAL := $(BIN)           # plain `make` builds ./hack, whatever rules follow
SRCS    := globals port hack.cmd hack.obj hack.misc hack.lev hack.mon hack.mattk hack.move hack.inv hack.pri hack.save
OBJS    := $(addprefix $(OBJDIR)/,$(addsuffix .o,$(SRCS)))
HDRS    := $(wildcard src/*.h)

# The version command also names this reconstruction: "hamilton's reconstruction <tag>", the latest git tag (git describe, so
# "v1.2-3-gabc123" after commits past the tag, "-dirty" with local changes, or a bare commit id when there is no tag yet).
RECON_VERSION := $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)
$(OBJDIR)/.version: FORCE
	@mkdir -p $(OBJDIR)
	@echo '$(RECON_VERSION)' | cmp -s - $@ || echo '$(RECON_VERSION)' > $@
$(OBJDIR)/hack.cmd.o: $(OBJDIR)/.version
$(OBJDIR)/hack.cmd.o: override CFLAGS += -DHACK_RECON_VERSION='"$(RECON_VERSION)"'
FORCE:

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

# unit test of the timer table (cancel_slow_poison):  make timertest
timertest:
	$(CC) -std=c99 -O1 -g -Wall -Wextra -Isrc -Dmain=game_main -o timertest tools/timertest.c $(addprefix src/,$(addsuffix .c,$(SRCS)))
	./timertest

# check that the object type names in hack.h are the types the game prints:  make objtest
objtest:
	$(CC) -std=c99 -O1 -g -Wall -Wextra -Isrc -Dmain=game_main -o objtest tools/objtest.c $(addprefix src/,$(addsuffix .c,$(SRCS)))
	./objtest

# does every monster with an attack effect use it?  Needs the test hooks:  make attacktest
attacktest:
	$(CC) -std=c99 -O1 -g -Wall -Wextra -DHACK_TESTHOOKS -Isrc -Dmain=game_main -o attacktest tools/attacktest.c $(addprefix src/,$(addsuffix .c,$(SRCS)))
	@# the game's --More-- prompts read the keyboard: feed it spaces.  `timeout` is not on every system (not on macOS), so it is optional
	@t=$$(command -v timeout || command -v gtimeout || true); yes ' ' | $$t $${t:+300} ./attacktest 2>&1 >/dev/null | grep -a .

# situations that used to crash or hang, with the sanitizers:  make crashtest
crashtest:
	$(CC) -std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -Dmain=game_main \
	    -o crashtest tools/crashtest.c $(addprefix src/,$(addsuffix .c,$(SRCS)))
	ASAN_OPTIONS=detect_leaks=0 ./crashtest

# Everything that runs without HACK.EXE (what the GitHub workflow runs): the unit tests, then random keys on the sanitizer build, starting
# on dungeon levels 3 to 18 with many hit points so that the deep levels, mazes and special rooms are reached.  Needs python3.
PYTHON ?= python3
check: levtest timertest objtest attacktest crashtest fuzz
	@set -e; for sd in 1 2 3 4 5 6; do \
	    echo "smoke seed $$sd"; rc=0; out=$$(HACK_FUZZ_HP=900 HACK_FUZZ_LEVEL=$$((sd * 3)) $(PYTHON) tools/smoke.py ./hack_fuzz 3000 $$sd 2>&1) || rc=$$?; \
	    echo "$$out" | grep -a -E "^(sent|signal|SAN|Traceback|[A-Za-z]*Error)"; test $$rc -eq 0; \
	done
	@echo "check: ok"

# save and restore round trip (needs python3 with pyte: pip install pyte).  Two games; one that
# ends before the save is replaced by another
check-save: hack
	@set -e; for sd in 2 3; do $(PYTHON) tools/savetest.py ./hack $$sd; done     # no pipe: its exit status must count

# build with the HACK_DOSTIME test hook for comparison against HACK.EXE: ./hack_test
testbin:
	$(MAKE) OBJDIR=obj_test BIN=hack_test CFLAGS="-std=c99 -O1 -g -Wall -Wextra -DHACK_TESTHOOKS" hack_test

asan:
	$(MAKE) OBJDIR=obj_asan BIN=hack_asan CFLAGS="-std=c99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer" hack_asan

# every warning clang has, as errors, except the ones that do not apply to this code:
#   -Wpadded                      struct layout is not something to tune here
#   -Wunsafe-buffer-usage         (newer clang) flags every array index and pointer arithmetic, which is how this C code works
#   -Wimplicit-void-ptr-cast      C++ compatibility; this is C
#   -Wdeclaration-after-statement C99 allows it
#   -Wreserved-macro-identifier   config.h must define _POSIX_C_SOURCE
#   -Wpoison-system-directories   about the toolchain's include paths, not the code
WARN_CLANG := -Weverything -Wpedantic -Wno-padded -Wno-implicit-void-ptr-cast -Wno-unsafe-buffer-usage \
              -Wno-declaration-after-statement -Wno-reserved-macro-identifier -Wno-poison-system-directories
WARN_GCC   := -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 -Wcast-align -Wwrite-strings -Wundef -Wredundant-decls \
              -Wnull-dereference -Wduplicated-cond -Wlogical-op
WARNFLAGS  := $(shell $(CC) -Weverything -fsyntax-only -x c /dev/null >/dev/null 2>&1 && echo '$(WARN_CLANG)' || echo '$(WARN_GCC)')
CSRCS      := $(addprefix src/,$(addsuffix .c,$(SRCS)))
DATADIR_DEF := -DHACK_DATADIR='"$(CURDIR)/data"'

warn:
	@set -e; for f in $(CSRCS); do $(CC) -std=c99 -O2 -c -o /dev/null $(WARNFLAGS) -Werror -Isrc $(DATADIR_DEF) $$f; done; echo "no warnings"

# clang's static analyzer.  Expected: five dead stores that follow the EXE's structure; nothing else.
analyze:
	@set -e; for f in $(CSRCS); do $(CC) -std=c99 --analyze -Xanalyzer -analyzer-output=text -o /dev/null -Isrc $(DATADIR_DEF) $$f; done

# Line and function coverage of the game, from the recorded sessions plus FUZZ random item sessions compared with HACK.EXE (needs
# clang's -fprofile-instr-generate, llvm-profdata and llvm-cov, the .venv of tools/README.md and HACK.EXE; takes several minutes).
# make coverage FUZZ=0 uses the recorded sessions only.  The report is printed and written to run/coverage/report.txt.
FUZZ ?= 40
coverage:
	$(MAKE) OBJDIR=obj_cov BIN=hack_cov CFLAGS="-std=c99 -O0 -g -DHACK_TESTHOOKS -fprofile-instr-generate -fcoverage-mapping" hack_cov
	tools/coverage.sh $(FUZZ)

clean:
	rm -rf obj_cov hack_cov run/coverage obj obj_asan obj2 obj_fuzz obj_test hack hack2 hack_fuzz hack_asan hack_test levtest levtest.dSYM timertest timertest.dSYM objtest objtest.dSYM attacktest attacktest.dSYM attacktest.log crashtest crashtest.dSYM
.PHONY: FORCE check check-save clean asan play levtest timertest objtest attacktest crashtest fuzz testbin coverage
