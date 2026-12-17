// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   standing_rule.c
 */
#include "standing_rule.h"

#include <limits.h>

void standing_rule_ok(standing_rule_t *r)
{
	/* When it last asked stays: a broker that takes the gateway and
	 * drops it again does not make it ask more often. */
	r->failures = 0;
}

bool standing_rule_failed(standing_rule_t *r, int64_t now_us)
{
	if (r->failures < UINT_MAX) {
		r->failures++;
	}
	if (r->failures < STANDING_FAILURES ||
	    (r->asked && now_us - r->asked_us < STANDING_ASK_AGAIN_US)) {
		return false;
	}
	r->asked = true;
	r->asked_us = now_us;
	return true;
}
