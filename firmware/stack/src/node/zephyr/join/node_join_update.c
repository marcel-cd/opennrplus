// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's message from the join server (plan 5.5, rule K2): the
 * Parameter Update with the next MAC key pair, over the join's OSCORE
 * context. The node seals with the new pair from now on — the gateway
 * opens with it already — and keeps the old one to open with. The
 * answer goes back on the CoJP endpoint.
 */

#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

void join_member_on_cojp(struct onrp_node *n, const uint8_t *data, size_t len)
{
	static struct onrp_oscore o;
	static uint8_t out[ONRP_COJP_MSG_MAX];
	struct onrp_cojp_update u;
	uint8_t index;
	size_t k = 0;
	int err;

	if (!join_osc_get(&o)) {
		LOG_WRN("a message from the join server, but no context of the join: dropped");
		return;
	}
	err = onrp_member_update_serve(&o, data, len, &u, out, sizeof(out), &k);
	if (err) {
		LOG_WRN("a message from the join server not taken (%d)", err);
		onrp_oscore_wipe(&o);
		return;
	}
	index = u.key_index;
	err = join_osc_save(&o);
	onrp_oscore_wipe(&o);
	if (err == 0) { /* replaces the pair under its index, else the one not sealing */
		err = onrp_node_keys_set(n, u.key_index, u.mac_cipher_key, u.mac_integrity_key);
		err = err ? err : onrp_node_keys_use(n, u.key_index);
	}
	memset(&u, 0, sizeof(u));
	if (err) {
		LOG_ERR("the join server's MAC keys not taken (%d)", err);
		return;
	}
	LOG_INF("MAC keys from the join server: Key Index %u, sealing with it", index);
	err = onrp_node_send(n, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, out, k);
	if (err < 0) {
		LOG_WRN("its answer not sent (%d): the join server asks again", err);
	}
}
