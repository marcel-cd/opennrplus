// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_report — what the join server decided, to the cloud
 * (doc/gateway/join-server.org): JoinNode and JoinLogEntry
 * (proto/cloud-uplink_001) on tb/<gw>/gw/join, as it happens, and the
 * whole registry and log again after each broker connect, so what
 * happened offline arrives too (the cloud keeps each log entry once by
 * its seq). Without a broker nothing is sent; the next connect heals it.
 *
 * A node's report carries its join record when this gateway has one:
 * the cloud keeps it for the gateway that serves the node next,
 * and gives it to one that asks (join_report_need; the answer comes as a
 * JoinCommand, join_cmd.c). The record is a secret: never logged.
 */

#pragma once

#include <stdbool.h>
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
	JOIN_REPORT_KEYS = 6, /* the Key Index it holds */
	JOIN_REPORT_RECORD = 7, /* it answered an update: its record moved on */
} join_report_change_t;

/* Subscribes to BROKER_EVENT_CONNECTED for the sync. */
esp_err_t join_report_init(void);
/* A node (its public key from the registry and its join record, neither
 * once removed). false: not handed over (no session, the queue full).
 * Any task. */
bool join_report_node(join_report_change_t change, const join_registry_entry_t *e);
/* This gateway serves the node and has no record of its join, or one
 * that no longer works: the cloud is asked for it (CHANGE_NEED). Any task. */
void join_report_need(const uint8_t eui64[8], uint32_t long_rd_id);
/* An unknown node waits for the operator: with the key it
 * proved in EDHOC. Any task. */
void join_report_pending(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			 uint16_t hw_model);
/* A log entry (join_log.c calls it for each new one). Any task. */
void join_report_log(const join_log_entry_t *e, uint32_t seq);
