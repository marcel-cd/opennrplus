// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Zephyr's <zephyr/sys/util.h> for an app in the simulator: the macros
 * apps use most, written anew. */

#ifndef SIM_ZEPHYR_SYS_UTIL_H_
#define SIM_ZEPHYR_SYS_UTIL_H_

#include <stddef.h>
#include <stdint.h>

#define ARRAY_SIZE(a)     (sizeof(a) / sizeof((a)[0]))
#define ARG_UNUSED(x)     (void)(x)
#define BIT(n)            (1UL << (n))
#define BIT_MASK(n)       (BIT(n) - 1UL)
#define MIN(a, b)         (((a) < (b)) ? (a) : (b))
#define MAX(a, b)         (((a) > (b)) ? (a) : (b))
#define CLAMP(v, lo, hi)  (((v) < (lo)) ? (lo) : (((v) > (hi)) ? (hi) : (v)))
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define CONTAINER_OF(ptr, type, field) ((type *)(((char *)(ptr)) - offsetof(type, field)))
#define Z_STRINGIFY(x)    #x
#define STRINGIFY(s)      Z_STRINGIFY(s)
#define likely(x)         __builtin_expect(!!(x), 1)
#define unlikely(x)       __builtin_expect(!!(x), 0)

/* IS_ENABLED(CONFIG_X): 1 when CONFIG_X is defined as 1, else 0 — as
 * Zephyr's, usable in if () and #if. */
#define Z_IS_ENABLED_XXXX1        _YYYY,
#define IS_ENABLED(config)        Z_IS_ENABLED1(config)
#define Z_IS_ENABLED1(config)     Z_IS_ENABLED2(Z_IS_ENABLED_XXXX##config)
#define Z_IS_ENABLED2(one_or_two) Z_IS_ENABLED3(one_or_two 1, 0)
#define Z_IS_ENABLED3(ignore, val, ...) val

#endif /* SIM_ZEPHYR_SYS_UTIL_H_ */
