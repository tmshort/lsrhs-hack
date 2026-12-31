/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* config.h -- feature-test macros.  These must be defined before the first system header is included, so a
 * source file that needs them includes this file first (port.c does; it is the only file that calls POSIX
 * functions such as localtime_r, strcasecmp and select). */
#ifndef HACK_CONFIG_H
#define HACK_CONFIG_H

#define _POSIX_C_SOURCE 200809L   /* localtime_r, strcasecmp, select ... under strict -std=c99 (glibc) */
#define _DARWIN_C_SOURCE 1         /* keep macOS's usual extras */

/* Where the read-only data files (the help text `moves`) are found when they are not in $HACKDIR / the current
 * directory.  The Makefile and CMakeLists.txt set it to the absolute path of the source tree's data/. */
#ifndef HACK_DATADIR
#define HACK_DATADIR "data"
#endif

#endif
