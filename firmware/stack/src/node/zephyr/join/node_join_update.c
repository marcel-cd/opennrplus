// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's message from the join server (plan 5.5, 4.5d-3; rules K2, C1):
 * the Parameter Update over the join's OSCORE context with what the node
 * lacks — a pair to hold, the switch to it (node_join_keys.c), the
 * network's MAC configuration: checked and run on both instances and kept
 * (onrp_node_settings_set()); one the node refuses is answered 4.00 and
 * the join server sends it no more. The answer goes back on the CoJP
 * endpoint.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>
#include <onrp/mac/config_pb.h>
#include <onrp/node_net.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

/* The network's settings onto the build's. */
static int take_cfg(struct onrp_node *n, const uint8_t *pb, size_t len)
{
	static onrp_cfg_MacConfig m;
	struct onrp_mac_cfg c;
	const char *why = "it does not decode";
	int err = onrp_mac_cfg_pb_decode(pb, len, &m);

	onrp_mac_cfg_defaults(&c);
	m.radio.has_channel = false; /* the app's or the parent's */
	if (err == 0) {
		err = onrp_mac_cfg_from_pb(&c, &m);
		why = "a value out of its type";
	}
	if (err >= 0) {
		if (err > 0) {
			LOG_WRN("settings v%u: %d airtime setting(s) of profiles this firmware lacks",
				c.version, err);
		}
		err = onrp_node_settings_set(n, &c, &why);
	}
	if (err) {
		LOG_ERR("settings v%u from the join server refused: %s", m.version,
			why ? why : "?");
		return -EINVAL;
	}
	LOG_INF("settings v%u from the join server: running and kept", c.version);
	return 0;
}

static int take(void *ctx, const struct onrp_cojp_update *u)
{
	struct onrp_node *n = ctx;
	int err = join_keys_take(n, u);

	if (err) {
		LOG_ERR("the join server's MAC keys not taken (%d)", err);
		return err;
	}
	return u->mac_cfg_len > 0U ? take_cfg(n, u->mac_cfg, u->mac_cfg_len) : 0;
}

void join_member_on_cojp(struct onrp_node *n, const uint8_t *data, size_t len)
{
	static struct onrp_oscore o;
	static struct onrp_cojp_update u;
	static uint8_t out[ONRP_COJP_MSG_MAX];
	size_t k = 0;
	int err;

	if (!join_osc_get(&o)) {
		LOG_WRN("a message from the join server, but no context of the join: dropped");
		return;
	}
	err = onrp_member_update_serve(&o, data, len, &u, take, n, out, sizeof(out), &k);
	memset(&u, 0, sizeof(u)); /* the keys */
	if (err) {
		LOG_WRN("a message from the join server not taken (%d)", err);
		onrp_oscore_wipe(&o);
		return;
	}
	err = join_osc_save(&o);
	onrp_oscore_wipe(&o);
	if (err) {
		/* Its sequence number not kept: no answer (the join server asks
		 * again; a context that went back would repeat a nonce). */
		LOG_ERR("the join's context not kept (%d): no answer", err);
		return;
	}
	err = onrp_node_send(n, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, ONRP_NODE_QOS_0, out, k);
	if (err < 0) {
		LOG_WRN("its answer not sent (%d): the join server asks again", err);
	}
}
