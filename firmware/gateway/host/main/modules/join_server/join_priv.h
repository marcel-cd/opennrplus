// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join_server internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include <onrp/join/jrc.h>
#include <onrp/mac/config.h>

/* The network's join key pair and its credential (join_key.c). */
typedef struct {
	uint8_t sk[32], x[32], y[32];
	uint8_t kid;
	uint8_t cred[ONRP_EDHOC_CRED_MAX];
	size_t cred_len;
	char fp[2 * ONRP_EDHOC_FINGERPRINT_LEN + 1];
} join_key_t;

esp_err_t join_key_load(join_key_t *k);

/* The admission (J2) for onrp_jrc (join_admit.c). */
void join_admit(void *user, const struct onrp_jrc_node *node, struct onrp_cojp_resp *resp);

/* The Local window (join_admit.c): open for one node. */
void join_window_open(uint32_t seconds);
void join_window_close(void);
uint32_t join_window_left_s(void);
/* The join task: closes a window whose time is over. */
void join_window_tick(void);

/* What the join task's queue carries (join_server.c): a pledge's
 * message, a child lost, a wake-up for the window's timer, the button,
 * a new join part of the NetworkConfig (plan 3.4c). */
enum { JOIN_ITEM_MSG, JOIN_ITEM_LOST, JOIN_ITEM_WAKE, JOIN_ITEM_BUTTON, JOIN_ITEM_NETWORK };
/* Wake the join task with one of the kinds without data: any task, or
 * the button's interrupt. */
void join_server_post(uint8_t kind);
void join_server_post_from_isr(uint8_t kind);

/* The gateway's button (join_button.c, plan 4.9): its interrupt queues
 * a press for the join task, which opens the Local window if it is still
 * held. */
esp_err_t join_button_init(void);
bool join_button_pressed(void);

/* The bus events the join server follows (join_events.c): the radio's
 * boot, the NetworkConfig's join part. */
void join_events_init(void);

/* The join.* configuration keys: the defaults and the cloud's
 * NetworkConfig (join_cfg.c; init before the first join_cfg()). */
esp_err_t join_cfg_init(void);
void join_cfg(struct onrp_mac_cfg *c);

/* "1285…f2b2"-style hex of an EUI-64, 17 chars with the NUL. */
void join_eui64_str(const uint8_t eui64[8], char out[17]);
