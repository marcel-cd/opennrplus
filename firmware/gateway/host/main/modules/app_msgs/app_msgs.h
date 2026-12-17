// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file   app_msgs.h
 * @brief  The nodes' app messages as the gateway saw them, without a
 *         cloud (doc/gateway/network-owner.org): the last of each node
 *         (when, its length, its first 64 octets) and the last 256 of all
 *         (when, the node, up to 240 octets), for the setup page and its
 *         download. In PSRAM, gone at a restart. A cloud gets them as
 *         before (mesh_relay.c, mqtt_pub.c): this is beside that.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define APP_MSGS_HEAD  64U  /* octets kept of each node's last message */
#define APP_MSGS_KEPT  240U /* octets kept of each of the last messages */
#define APP_MSGS_LAST  256U /* messages kept */
#define APP_MSGS_NODES 128U /* nodes whose last message is kept */

typedef struct {
	uint8_t eui64[8];
	int64_t up_ms;   /* when: milliseconds since the gateway's start */
	int64_t wall_s;  /* when: Unix time, 0 without the clock (SNTP) */
	uint16_t len;    /* the message's length */
	uint16_t kept;   /* octets of it in data */
	uint8_t data[APP_MSGS_KEPT];
} app_msgs_msg_t;

/* Its memory in PSRAM. Without it (none free) nothing is kept: said once. */
esp_err_t app_msgs_init(void);

/* A node's app message (mesh_relay.c, the SLIP receive task). Quick. */
void app_msgs_note(const uint8_t eui64[8], const uint8_t *data, size_t len);

/* The last message of this node (data: its first APP_MSGS_HEAD octets);
 * false if none since the start. Any task. */
bool app_msgs_last(const uint8_t eui64[8], app_msgs_msg_t *out);

/* The last messages, oldest first, a copy each, until visit returns
 * false. Any task. */
typedef bool (*app_msgs_visit_fn)(const app_msgs_msg_t *m, void *user);
void app_msgs_iter(app_msgs_visit_fn visit, void *user);
