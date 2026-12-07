// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join_server internals shared by its files (not an API). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#include <onrp/join/cojp.h>
#include <onrp/join/jrc.h>
#include <onrp/join/member.h>
#include <onrp/mac/config.h>

#include "join_log.h"
#include "join_registry.h"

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

/* The windows (join_window.c): Local, for one unknown node; Remote,
 * the operator's (plan 3.4d2), unknown nodes wait as pending. seconds
 * JOIN_WINDOW_UNTIL_CLOSED: until closed. Any task. */
#define JOIN_WINDOW_UNTIL_CLOSED 0xFFFFFFFFu
void join_window_open(join_how_t how, uint32_t seconds);
void join_window_close(join_how_t how);
/* Seconds left of one window, of the longer one; 0 closed. */
uint32_t join_window_left_how(join_how_t how);
uint32_t join_window_left_s(void);
/* Either window open. */
bool join_window_is_open(void);
/* An unknown node uses up the Local window: true if it was open. */
bool join_window_take(void);
/* The join task: when the next window ends, 0 none; close the ones
 * whose time is over. */
uint32_t join_window_next_s(void);
void join_window_tick(void);

/* The cloud's roster at the join server (join_roster.c, plan 3.4d1):
 * nodes released or blocked in the cloud leave the registry. Init after
 * the registry; sync on the join task after each roster. */
void join_roster_init(void);
void join_roster_sync(void);
/* A node out of the registry: logged, reported; `join remove` also tells
 * the radio. ESP_ERR_NOT_FOUND if not registered. */
esp_err_t join_remove(const uint8_t eui64[8], join_removed_t who);

/* What the join task's queue carries (join_server.c): a pledge's
 * message, a child lost, a wake-up for the window's timer, the button,
 * a new join part of the NetworkConfig (plan 3.4c), a new roster (plan
 * 3.4d1). */
enum {
	JOIN_ITEM_MSG,
	JOIN_ITEM_LOST,
	JOIN_ITEM_WAKE,
	JOIN_ITEM_BUTTON,
	JOIN_ITEM_NETWORK,
	JOIN_ITEM_ROSTER,
	JOIN_ITEM_UPDATE, /* new MAC keys or settings in the NetworkConfig (5.5, 4.5d-3) */
	JOIN_ITEM_LAST = JOIN_ITEM_UPDATE
};
/* One item of the join task's queue: a pledge's message names the
 * pledge (eui64); relayed, the router it came through (via, plan 4.5d-2). */
typedef struct {
	uint8_t kind;
	uint8_t eui64[8];
	bool relayed;
	uint8_t via[8];
	uint16_t len;
	uint8_t data[ONRP_COJP_MSG_MAX];
} item_t;
/* Into the join task's queue; false: full (the pledge repeats). */
bool join_server_queue(const item_t *it);

/* The radio's frames (join_frames.c): a pledge's message in (`M` on the
 * CoJP endpoint, or relayed by a router on the relay endpoint), a child
 * lost (`E`); the answer out — a `P` frame to a pledge of the gateway's
 * own, a `D` frame on the relay endpoint to the router it came through. */
esp_err_t join_frames_init(void);
void join_frames_answer(const item_t *it, const uint8_t *msg, size_t len);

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
 * boot, the NetworkConfig's join part, the roster. */
void join_events_init(void);

/* The operator's JoinCommand on tb/<gw>/join/cmd (join_cmd.c, plan 3.4d2). */
void join_cmd_init(void);

/* The join.* configuration keys: the defaults and the cloud's
 * NetworkConfig (join_cfg.c; init before the first join_cfg()). */
esp_err_t join_cfg_init(void);
void join_cfg(struct onrp_mac_cfg *c);

/* Each node's OSCORE context of its join and what it has (join_osc.c,
 * plan 5.5, 4.5d-3): the pair it holds, the one it seals with, the
 * configuration version it runs (struct onrp_member_state). */
esp_err_t join_osc_init(void);
esp_err_t join_osc_put(uint32_t long_rd_id, const struct onrp_oscore *o,
		       const struct onrp_member_state *st);
esp_err_t join_osc_take(uint32_t long_rd_id, struct onrp_oscore *o,
			struct onrp_member_state *st);
/* What it has; false: no context stored. */
bool join_osc_state(uint32_t long_rd_id, struct onrp_member_state *st);
void join_osc_remove(uint32_t long_rd_id);

/* The updates to the members (join_update.c, plan 5.5, 4.5d-3), on the
 * join task: the jrc's joined() callback; new keys or settings (scan
 * now); the time to the next scan (0: none) and the scan; a member's
 * answer (true: it was one). */
void join_update_on_joined(void *user, const struct onrp_jrc_node *node,
			   const struct onrp_oscore *osc);
void join_update_kick(void);
uint32_t join_update_wait_ms(void);
void join_update_tick(void);
bool join_update_on_uplink(const uint8_t eui64[8], const uint8_t *data, size_t len);

/* "1285…f2b2"-style hex of an EUI-64, 17 chars with the NUL. */
void join_eui64_str(const uint8_t eui64[8], char out[17]);
