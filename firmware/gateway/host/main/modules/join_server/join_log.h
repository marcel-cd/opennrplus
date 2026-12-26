// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_log — what the join server decided (doc/architecture.org J2, J3;
 * doc/security.org (l)): admissions, refusals, unknown attempts, failed
 * EDHOC runs, removals, the Local window. A ring of the last
 * JOIN_LOG_MAX entries in NVS, kept across a reset; each one to the
 * cloud's audit when there is one (join_report.h). An entry's
 * seq is its number among all ever written.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define JOIN_LOG_MAX 32U

typedef enum {
	JOIN_LOG_ADMITTED = 1, /* detail: join_how_t */
	JOIN_LOG_REJOINED,     /* the same key again */
	JOIN_LOG_PENDING,      /* waits for the operator */
	JOIN_LOG_REFUSED,      /* detail: join_log_why_t */
	JOIN_LOG_EDHOC_FAILED, /* detail: -errno; eui64: the radio's name for the pledge */
	JOIN_LOG_REMOVED,      /* detail: join_removed_t */
	JOIN_LOG_WINDOW_OPEN,  /* detail: seconds, -1 until closed; how: the window */
	JOIN_LOG_WINDOW_CLOSED, /* how: the window */
} join_log_event_t;

typedef enum {
	JOIN_WHY_ANOTHER_KEY = 1, /* the EUI-64 is registered with another key */
	JOIN_WHY_CLOSED,          /* unknown, and joining is not open */
	JOIN_WHY_FULL,            /* no room in the registry or no Long RD ID */
	JOIN_WHY_NO_NETWORK,      /* this gateway has no network yet */
	JOIN_WHY_BLOCKED,         /* blocked by the operator */
	JOIN_WHY_REMOVED,         /* removed here, the cloud was not told yet */
} join_log_why_t;

/* Who took a node out of the registry. */
typedef enum {
	JOIN_REMOVED_HERE = 0,     /* `join remove` at the gateway */
	JOIN_REMOVED_RELEASED = 1, /* released in the cloud */
	JOIN_REMOVED_BLOCKED = 2,  /* blocked in the cloud */
} join_removed_t;

typedef struct {
	uint32_t t;      /* unix seconds; below 1e9: seconds since boot (no time yet) */
	uint8_t event;   /* join_log_event_t */
	uint8_t how;     /* the window's events: join_how_t (Local, Remote); else 0 */
	int16_t detail;
	uint8_t eui64[8];
} join_log_entry_t;

esp_err_t join_log_init(void);
/* eui64 may be NULL. */
void join_log_add(join_log_event_t ev, const uint8_t eui64[8], int detail);
/* A window opened (for seconds; 0xFFFFFFFF until closed) or closed; how:
 * join_how_t, Local or Remote. */
void join_log_window(bool open, uint8_t how, uint32_t seconds);
/* The entries out, in RAM and NVS (they name the nodes of a network the
 * gateway has forgotten); the count stays, so a later entry's seq is
 * not one a cloud has seen. */
void join_log_clear(void);
/* Oldest first, until visit returns false. */
void join_log_iter(bool (*visit)(const join_log_entry_t *e, uint32_t seq, void *user), void *user);
const char *join_log_event_str(uint8_t event);
const char *join_log_why_str(int why);
