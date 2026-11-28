// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file fleet_push.h
 * @brief Push the OpenNR+ network config (`!F`) to the radio. See fleet_push.c.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define FLEET_PUSH_KEY_LEN 16

/* The network config the radio gets as `!F` (doc/gateway/host-link.md). */
typedef struct {
	uint32_t network_id;
	uint32_t sink_long_rd_id;
	uint8_t  key_cipher[FLEET_PUSH_KEY_LEN];
	uint8_t  key_integrity[FLEET_PUSH_KEY_LEN];
	uint16_t channel;    /* 0 = the radio scans */
} fleet_push_net_t;

esp_err_t fleet_push_init(void);

/* Read the stored config. false (and *out zeroed) if none is stored. */
bool fleet_push_net_get(fleet_push_net_t *out);

/* Store a config (NVS) and push it to the radio now. NULL clears it
 * (the radio then gets an all-zero `!F` and keeps its MAC down). */
esp_err_t fleet_push_net_set(const fleet_push_net_t *net);
