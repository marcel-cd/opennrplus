// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Plain-C helpers for the portable parts of the stack (PHY helpers, MAC
 * core, simulator), so they need no Zephyr header. Arguments of MIN /
 * MAX / CLAMP are evaluated more than once.
 */

#ifndef ONRP_UTIL_H_
#define ONRP_UTIL_H_

#define ONRP_BIT(n)           (1UL << (n))
#define ONRP_ARRAY_SIZE(a)    (sizeof(a) / sizeof((a)[0]))
#define ONRP_MIN(a, b)        ((a) < (b) ? (a) : (b))
#define ONRP_MAX(a, b)        ((a) > (b) ? (a) : (b))
#define ONRP_CLAMP(v, lo, hi) ONRP_MIN(ONRP_MAX((v), (lo)), (hi))

#endif /* ONRP_UTIL_H_ */
