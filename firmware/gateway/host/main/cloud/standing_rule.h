// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   standing_rule.h
 * @brief  The broker's failures in a row, and when they are a reason to
 *         ask the cloud (standing.h). Plain C: no clock, no bus — the
 *         caller brings the time.
 */
#ifndef CLOUD_STANDING_RULE_H
#define CLOUD_STANDING_RULE_H

#include <stdbool.h>
#include <stdint.h>

/* Failures in a row that make the gateway ask … */
#define STANDING_FAILURES     3U
/* … and how soon it asks again while they go on. */
#define STANDING_ASK_AGAIN_US (5LL * 60LL * 1000000LL)

typedef struct {
	unsigned int failures; /* in a row, no session since */
	bool         asked;    /* failures made it ask before … */
	int64_t      asked_us; /* … then */
} standing_rule_t;

/* A session with the broker began, or the network went away: what
 * failed before does not count on. */
void standing_rule_ok(standing_rule_t *r);

/* An attempt to connect failed, or a session ended, at now_us (any
 * clock that only goes forward). true: ask the cloud now. */
bool standing_rule_failed(standing_rule_t *r, int64_t now_us);

#endif /* CLOUD_STANDING_RULE_H */
