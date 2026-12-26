// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_server — the join server on the gateway host
 * (doc/architecture.org J2, J3, K1; doc/join/protocol.org). Pledges that
 * reach this gateway directly talk to it on the CoJP endpoint: EDHOC
 * with the network's join key, then the CoJP Join Request over OSCORE.
 * It works without the cloud: its own node registry, Long RD IDs and
 * log (join_registry.h, join_log.h); the Network ID and MAC keys it
 * hands out are the network's (net_config).
 *
 * The protocol work (four P-256 multiplications per join) runs on its
 * own task, never on the SLIP receive task.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* Call after slip_bridge_init, device_roster_init and net_config_init. */
esp_err_t join_server_init(void);

/* A pledge's message on the CoJP endpoint, named by the radio's pseudo
 * EUI-64 (mesh_relay, SLIP receive task): queued for the join task. */
void join_server_handle_uplink(const uint8_t eui64[8], const uint8_t *payload, size_t len);
/* A pledge's message a router relayed (the relay endpoint):
 * {pledge EUI-64, message} from that router (mesh_relay); the answer goes
 * back through it. */
void join_server_handle_relay(const uint8_t router[8], const uint8_t *payload, size_t len);

/* A member's application message arrived (mesh_relay, SLIP receive task):
 * the join server asks the cloud for the record of that node's join if it
 * has none (join_need.c). Quick: RAM only, never the network. */
void join_server_heard(const uint8_t eui64[8]);

/* Local admission (J2): joining open at this gateway for one node, for
 * `seconds` (0: join.window_s). Close: both windows. */
void join_server_open(uint32_t seconds);
void join_server_close(void);

/* Remote (J2): joining opened by the operator for `seconds`
 * (0xFFFFFFFF until closed), 0 closes it; unknown nodes wait as pending.
 * Any task. */
void join_server_remote(uint32_t seconds);

/* For the gateway's status: seconds left (0 closed, 0xFFFFFFFF until
 * closed) and the window, join_how_t — Remote if the operator's is open,
 * else Local; 0 when closed. Any task. */
void join_server_joining(uint32_t *left_s, uint8_t *how);

typedef struct {
	char key_fp[33];       /* the network's join key */
	uint32_t window_left_s; /* Local; 0: closed */
	uint32_t remote_left_s; /* Remote; 0: closed, 0xFFFFFFFF until closed */
	unsigned int sessions;  /* pledges in the middle of a join */
	unsigned int nodes;     /* in the registry */
	uint32_t answers;       /* messages sent to pledges since boot */
	uint32_t stack_left;    /* the join task's stack never used, octets */
	uint32_t heap_free, heap_lowest;
} join_server_status_t;

void join_server_status(join_server_status_t *out);

/* The gateway's own join key pair's private key (J3, K1; NVS join/sk),
 * made at the first call if there is none: the join key of a network the
 * gateway makes. Never logged. ESP_OK, or an NVS / crypto error. Any task. */
esp_err_t join_server_own_key(uint8_t sk[32]);

/* From the record of its join (K2), of the node with this Long RD ID: the
 * Key Index of the newest MAC pair it holds, and of the one it seals with
 * (the switch it answered last); 0xFF not known. false: no record of it.
 * Any task. */
bool join_server_node_keys(uint32_t long_rd_id, uint8_t *holds, uint8_t *seals);

/* Another MAC key pair is about to come under this Key Index (K2): a key
 * change begins, or starts over while its pair is handed out; a follower
 * gets the owner's. net_config calls it before it stores the pair, after
 * net_config_pairs() went up: no node counts as holding the index any
 * more (its record, in NVS), and no answer to an update sent before makes
 * it so again. ESP_OK; an NVS error: a record was not stored, do not
 * store the pair. Any task. */
esp_err_t join_server_pair_changes(uint8_t key_index);

/* The registry and the nodes' records are there. Any task. */
bool join_server_is_up(void);

/* The members can be sent an update now: the gateway has no cloud, or a
 * session with it (join_ssn.h says why). Any task. */
bool join_server_may_send(void);

/* A node out of the registry at the gateway (the setup page): logged,
 * reported to the cloud, the radio told; the network's keys change (K2,
 * net_config_rekey_start()). ESP_OK; ESP_ERR_NOT_FOUND not registered;
 * an NVS error. Any task. */
esp_err_t join_server_remove(const uint8_t eui64[8]);

/* The dev shell's `join` commands (join_shell.c). */
void join_shell_register(void);
