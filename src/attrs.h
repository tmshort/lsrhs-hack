/* SPDX-License-Identifier: BSD-3-Clause
 * Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
 * Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
 * https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md. */
/* attrs.h -- compiler attributes that let the compiler check the code (format strings, noreturn, ...).
 * They expand to nothing with a compiler that does not know them. */
#ifndef HACK_ATTRS_H
#define HACK_ATTRS_H

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(fmt, args)  __attribute__((format(printf, fmt, args)))   /* checks the calls against the format */
#define NORETURN                __attribute__((noreturn))
#define MALLOC_LIKE             __attribute__((malloc, alloc_size(1)))       /* new memory of argument-1 bytes */
#define FALLTHROUGH             __attribute__((fallthrough))                 /* intended case fall-through */
#define UNUSED                  __attribute__((unused))                      /* a parameter that is not used */
#else
#define PRINTF_LIKE(fmt, args)
#define NORETURN
#define MALLOC_LIKE
#define FALLTHROUGH             ((void)0)
#define UNUSED
#endif

#endif
