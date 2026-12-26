// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The owner's key changes (K2), shared by net_config_rekey.c (the
 * phases) and net_config_rekey_run.c (when they start and move on).
 * Everything here under net_config_lock(). Not an API. */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "net_config.h"

/* In NVS (CFG_NET_PHASE), 76 octets. */
typedef struct __attribute__((packed)) {
	uint8_t ver;
	uint8_t phase;     /* rekey_phase_t */
	uint8_t known;     /* requests is the count of this gateway's cloud */
	uint8_t pending;   /* a start waits (rekey_wait_t says for what) */
	uint32_t requests; /* NetworkConfig.rekey_requests taken */
	uint16_t followers, away; /* NetworkConfig.followers, followers_away */
	char reason[NET_CONFIG_REASON_MAX];
	char pending_reason[NET_CONFIG_REASON_MAX];
} rekey_rec_t;

/* The record in RAM, and into NVS. */
rekey_rec_t *net_config_rekey_rec(void);
void net_config_rekey_save(void);
/* The same once more, if NVS did not take it the last time. */
void net_config_rekey_save_missed(void);
/* Seconds since the phase began (since the start, if it restarted in it). */
uint32_t net_config_rekey_age_s(void);
/* A tick: the seconds the phase ran, runs: it runs now (rekey_stands()). */
uint32_t net_config_rekey_ran_s(bool runs);

/* The steps: a key change begins now (a grace under way ends first; the
 * next pair handed out); the radio seals with the next pair; the old one
 * goes. */
esp_err_t net_config_rekey_begin(const char *reason);
void net_config_rekey_switch(void);
void net_config_rekey_finish(void);

/* net_config_rekey_run.c: the tick and the bus events; what a start waits
 * for and whether the phase stands still, into *out. */
esp_err_t net_config_rekey_run_init(void);
void net_config_rekey_where(net_config_rekey_t *out);
