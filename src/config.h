/* SPDX-License-Identifier: CC-BY-NC-SA-4.0
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE and README.md. */
/* config.h -- feature-test macros.  These must be defined before the first system header is included, so a
 * source file that needs them includes this file first (port.c does; it is the only file that calls POSIX
 * functions such as localtime_r, strcasecmp and select). */
#ifndef HACK_CONFIG_H
#define HACK_CONFIG_H

#define _POSIX_C_SOURCE 200809L   /* localtime_r, strcasecmp, select ... under strict -std=c99 (glibc) */
#define _DARWIN_C_SOURCE 1         /* keep macOS's usual extras */

#endif
