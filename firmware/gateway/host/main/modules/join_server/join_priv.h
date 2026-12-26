// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 * the operator's, unknown nodes wait as pending. seconds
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

/* The cloud's roster at the join server (join_roster.c):
 * nodes released or blocked in the cloud leave the registry. Init after
 * the registry; sync on the join task after each roster. */
void join_roster_init(void);
void join_roster_sync(void);
/* What it noted of the cloud's roster, out. */
void join_roster_clear(void);
/* A node out of the registry: logged, reported; removed here, the radio is
 * told and the cloud's word on it does not count until it took the
 * removal (join_removed_add()). Not ESP_OK: it was not removed —
 * ESP_ERR_NOT_FOUND not registered, ESP_ERR_NO_MEM too many removed that
 * the cloud was not told of, or an NVS error. */
esp_err_t join_remove(const uint8_t eui64[8], join_removed_t who);

/* The nodes removed at this gateway that the cloud does not know of yet
 * (join_removed.c). Init after the registry and the records, before the
 * roster: it ends a removal the power broke off. */
esp_err_t join_removed_init(void);
/* The registry was read from the store: a node of the list that is in it
 * leaves it, or was admitted anew since and leaves the list. */
void join_removed_check(void);
/* Before the node leaves the registry. ESP_OK, also without a cloud;
 * ESP_ERR_NO_MEM the list is full, or an NVS error: do not remove it.
 * Any task. */
esp_err_t join_removed_add(const uint8_t eui64[8], uint32_t long_rd_id);
/* It was removed here: the cloud's word on it does not count. Quick, RAM
 * only. Any task. */
bool join_removed_has(const uint8_t eui64[8]);
/* It is in the registry again. */
void join_removed_let_in(const uint8_t eui64[8]);
/* Every one out (the cloud is forgotten). */
void join_removed_clear(void);
/* A session with the cloud began: it is told of every one. Any task. */
void join_removed_connected(void);
/* On the join task: the time to the next look (0: none), and the look. */
uint32_t join_removed_wait_ms(void);
void join_removed_tick(void);
void join_removed_iter(void (*visit)(const uint8_t eui64[8], uint32_t long_rd_id, void *user),
		       void *user);

/* What the join task takes (join_server.c): a message of a pledge or a
 * member (it waits in the inbox, join_inbox.c); from its queue a child
 * lost, a wake-up for the window's timer or the inbox, the button, a new
 * join part of the NetworkConfig, a new roster. */
enum {
	JOIN_ITEM_MSG,
	JOIN_ITEM_LOST,
	JOIN_ITEM_WAKE,
	JOIN_ITEM_BUTTON,
	JOIN_ITEM_NETWORK,
	JOIN_ITEM_ROSTER,
	JOIN_ITEM_LAST = JOIN_ITEM_ROSTER,
	/* With data, so never posted by its kind alone: */
	JOIN_ITEM_RECORD /* a member's join record from the cloud: join_record_t */
};
/* What a JOIN_ITEM_RECORD carries (the node's EUI-64 is the item's): the
 * cloud's NodeRecord. */
typedef struct {
	uint32_t long_rd_id;
	uint16_t hw_model;
	bool none; /* the cloud has no record of this node */
	uint8_t rec_len;
	uint8_t public_key[64]; /* P-256 x || y */
	uint8_t rec[ONRP_MEMBER_RECORD_MAX];
} join_record_t;
/* One item for the join task: a pledge's message names the pledge
 * (eui64); relayed, the router it came through (via). */
typedef struct {
	uint8_t kind;
	uint8_t eui64[8];
	bool relayed;
	uint8_t via[8];
	uint16_t len;
	union {
		uint8_t data[ONRP_COJP_MSG_MAX]; /* a pledge's message */
		join_record_t record;            /* JOIN_ITEM_RECORD */
	};
} item_t;
_Static_assert(sizeof(join_record_t) <= ONRP_COJP_MSG_MAX, "an item is no larger for it");
/* Into the join task's queue, waiting up to wait_ms for room (not the
 * SLIP receive task); false: full. */
bool join_server_queue_wait(const item_t *it, uint32_t wait_ms);
/* A child lost, from the SLIP receive task: dropped rather than taking
 * the queue's last place (its run gives way or ends by itself). */
void join_server_queue_lost(const uint8_t eui64[8]);

/* The messages of pledges and members (join_inbox.c), via NULL: over the
 * gateway's own radio. Put: the SLIP receive task; waiting and get: the
 * join task. */
esp_err_t join_inbox_init(void);
void join_inbox_put(const uint8_t via[8], const uint8_t eui64[8], const uint8_t *msg, size_t len);
bool join_inbox_waiting(void);
bool join_inbox_get(item_t *it);
/* An EUI-64 as the join library names a pledge, and back. */
uint64_t join_eui64_u64(const uint8_t eui64[8]);
void join_eui64_from_u64(uint64_t p, uint8_t eui64[8]);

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

/* The gateway's cloud is forgotten (CLOUD_EVENT_FORGOTTEN, join_events.c):
 * the join task clears what the join server holds of that cloud before it
 * looks at anything else. Its network went (NETCFG_EVENT_LEFT: a follower
 * with its cloud, a replaced board): the same, for that network's nodes.
 * Any task. */
void join_server_forget_cloud(void);
void join_server_forget_network(void);
/* That clearing (join_forget.c), on the join task; the pledges in the
 * middle of a join are join_server.c's to drop. */
void join_forget_cloud(void);
void join_forget_network(void);
void join_server_drop_sessions(void);

/* The registry's changes counted (join_changes.c): read at init, one
 * more at every admission and removal. */
void join_changes_init(void);
void join_changes_bump(void);

/* The gateway's button (join_button.c): its interrupt queues a press for
 * the join task. join_button_press(): it is a new press and still down;
 * from then on the button is watched until it is let go, and
 * BUTTON_EVENT_SHORT or, after 3 seconds, BUTTON_EVENT_HELD goes on the
 * bus. The join task opens the Local window, unless the setup page
 * claims the press. */
esp_err_t join_button_init(void);
bool join_button_press(void);

/* The bus events the join server follows (join_events.c): the radio's
 * boot, the NetworkConfig's join part, the roster. */
void join_events_init(void);

/* The operator's JoinCommand on tb/<gw>/join/cmd (join_cmd.c). */
void join_cmd_init(void);

/* The join.* and rekey.* settings: the join server takes the network's
 * MAC configuration from net_config_cfg() (rule C2: worked out in one
 * place, modules/net_config/net_config_cfg.c), never by itself. */

/* Each node's join record (join_osc.c): the
 * OSCORE context of its join and what it has — the pair it holds, the
 * one it seals with, the configuration version it runs (struct
 * onrp_member_state). The context's sequence number is the gateways'
 * (join_ssn.h). Any task. */
/* The number of this gateway's Long RD ID block (the NetworkConfig's);
 * 0: none. */
uint8_t join_block(void);
/* The record as it travels (<onrp/join/member.h>) into out: its length,
 * 0 if the node has none. Never into a log. */
size_t join_osc_export(uint32_t long_rd_id, uint8_t *out, size_t cap);
esp_err_t join_osc_put(uint32_t long_rd_id, const struct onrp_oscore *o,
		       const struct onrp_member_state *st);
esp_err_t join_osc_take(uint32_t long_rd_id, struct onrp_oscore *o,
			struct onrp_member_state *st);
/* What it has; false: no context stored. */
bool join_osc_state(uint32_t long_rd_id, struct onrp_member_state *st);
void join_osc_remove(uint32_t long_rd_id);
/* Around a record read, changed and written back: another task may take
 * a Key Index out of it (join_server_pair_changes()). Recursive. Inside,
 * nothing that takes the registry's lock or net_config's. */
void join_osc_init(void); /* before the others: the lock */
void join_osc_lock(void);
void join_osc_unlock(void);
/* Every node's, out of the store. */
void join_osc_clear(void);

/* The updates to the members (join_update.c), on the
 * join task: the jrc's joined() callback (join_joined.c); new keys or
 * settings (scan now); the time to the next scan (0: none) and the scan;
 * a member's answer (true: it was one). */
void join_update_on_joined(void *user, const struct onrp_jrc_node *node,
			   const struct onrp_oscore *osc);
/* The record of the join under way (join_joined.c), before the node hears
 * "ok", with the pair it is given: under key_index, read under that count
 * of net_config_pairs(). False: not stored, the record of an earlier join
 * is as it was. */
bool join_update_store(uint32_t long_rd_id, const struct onrp_oscore *osc, uint8_t key_index,
		       unsigned int pairs);
/* join_admit.c took the node of the join under way: admitted, or again
 * (JOIN_REPORT_ADMITTED / _REJOINED). The joined() callback that follows
 * reports it, with the join's record. */
void join_update_admitted(uint8_t change);
void join_update_kick(void);
/* One retry period from now (a node joined: after its association). */
void join_update_kick_later(void);
/* Now, asked for by any task: new keys, the broker's session is there, a
 * member that gave up its place is heard again. */
void join_update_request(void);
/* The update under way to this node is given up: its record changed. */
void join_update_drop(const uint8_t eui64[8]);
/* No update under way and none due: the members are gone. */
void join_update_clear(void);
uint32_t join_update_wait_ms(void);
void join_update_tick(void);
bool join_update_on_uplink(const uint8_t eui64[8], const uint8_t *data, size_t len);
/* One member's Parameter Update as a `D` frame (join_update_send.c): what
 * the plan says, with the network's newest pair and its MAC
 * configuration (cfg), over the node's record under this gateway's next
 * sequence number; bind for the answer. false: not sent. */
bool join_update_send(const join_registry_entry_t *e, const struct onrp_member_plan *p,
		      const uint8_t cipher[16], const uint8_t integrity[16], const uint8_t *cfg,
		      size_t cfg_len, struct onrp_oscore_bind *bind);

/* Asking the cloud for a member's join record (join_need.c;
 * the rule: join_ask.h). The join task tells it what it sees: a node of
 * the registry without a record (asked about when it is heard next), an
 * update that stayed unanswered, the cloud's word that it has none, that
 * the cloud gave a node's record, and that a node's record works (it
 * joined here, it answered an update) or the node is gone. Any task. */
void join_need_start(void); /* the join server is up: members' messages count */
void join_need_lacks(const uint8_t eui64[8]);
void join_need_unanswered(const uint8_t eui64[8], uint32_t long_rd_id);
/* It left its updates unanswered: none for it until it is heard again. */
bool join_need_waits(const uint8_t eui64[8], uint8_t *tries);
void join_need_none(const uint8_t eui64[8]);
void join_need_given(const uint8_t eui64[8]);
void join_need_done(const uint8_t eui64[8]);
/* Nothing noted of any node (the cloud is forgotten). */
void join_need_clear(void);
/* The joined node of the cloud's roster with this EUI-64: its Long RD ID
 * (not 0); false: not listed as joined. */
bool join_need_roster_id(const uint8_t eui64[8], uint32_t *long_rd_id);
/* A member of the cloud's roster asks to join here, and this gateway has
 * no record of its join: the cloud is asked for it (join_ask's limit).
 * true: one may come, the member asks again; false: the cloud has none,
 * or none can be asked now (no broker session, the registry full). */
bool join_need_member_joins(const uint8_t eui64[8], uint32_t long_rd_id);

/* A member's join record from the cloud (join_import.c), on the
 * join task: into the registry and the node's record, then the update
 * scan. The item is wiped. */
void join_import(item_t *it);

/* "1285…f2b2"-style hex of an EUI-64, 17 chars with the NUL. */
void join_eui64_str(const uint8_t eui64[8], char out[17]);
