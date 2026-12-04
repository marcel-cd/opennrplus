// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_report — what the join server decided, to the cloud (plan 3.4b,
 * doc/gateway/join-server.org): JoinNode and JoinLogEntry
 * (proto/cloud-uplink_001) on tb/<gw>/gw/join, as it happens, and the
 * whole registry and log again after each broker connect, so what
 * happened offline arrives too (the cloud keeps each log entry once by
 * its seq). Without a broker nothing is sent; the next connect heals it.
 */

#pragma once

#include <stdint.h>

#include "esp_err.h"

#include "join_log.h"
#include "join_registry.h"

/* = onrp.cloud.JoinNode.Change */
typedef enum {
	JOIN_REPORT_ADMITTED = 1,
	JOIN_REPORT_REJOINED = 2,
	JOIN_REPORT_REMOVED = 3,
	JOIN_REPORT_SYNC = 4,
	JOIN_REPORT_KEYS = 6, /* the Key Index it holds (plan 5.5) */
} join_report_change_t;

/* Subscribes to BROKER_EVENT_CONNECTED for the sync. */
esp_err_t join_report_init(void);
/* A node (its public key from the registry, none once removed). Any task. */
void join_report_node(join_report_change_t change, const join_registry_entry_t *e);
/* An unknown node waits for the operator (plan 3.4d2): with the key it
 * proved in EDHOC. Any task. */
void join_report_pending(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			 uint16_t hw_model);
/* A log entry (join_log.c calls it for each new one). Any task. */
void join_report_log(const join_log_entry_t *e, uint32_t seq);
