/*
 * TWIDS - Trip Wire Intrusion Detect System
 * types.h - fixed width-ish types and small helpers for C89.
 *
 * Copyright (C) 2026 The TWIDS Project.  BSD-2-Clause.
 */
#ifndef TWIDS_TYPES_H
#define TWIDS_TYPES_H

#include <stddef.h>

/*
 * We deliberately use unsigned long for the 64-bit-ish counters.  On LP64
 * systems this is a full 64 bits; on Windows LLP64 it is 32 bits, which is
 * plenty for millisecond interval arithmetic and epoch seconds until 2106.
 * Avoiding "long long" keeps the sources strictly ISO C90.
 */
typedef unsigned long twids_u64;
typedef long          twids_s64;
typedef unsigned int  twids_u32;
typedef int           twids_s32;
typedef unsigned short twids_u16;
typedef unsigned char  twids_u8;

#define TWIDS_U64_MAX (~(twids_u64)0)
#define TWIDS_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define TWIDS_UNUSED(x) ((void)(x))

#ifndef TWIDS_MIN
# define TWIDS_MIN(a, b) ((a) < (b) ? (a) : (b))
# define TWIDS_MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

#endif /* TWIDS_TYPES_H */
