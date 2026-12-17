// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's message from the join server (rules K2, C1):
 * the Parameter Update over the join's OSCORE context with what the node
 * lacks — a pair to hold, the switch to it (node_join_keys.c). The
 * network's settings come by the configuration data instead
 * (node_cfg.c): settings in an update are not taken. The answer goes back
 * on the CoJP endpoint.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>
#include <onrp/node_net.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

static int take(void *ctx, const struct onrp_cojp_update *u)
{
	struct onrp_node *n = ctx;
	int err = join_keys_take(n, u);

	if (err) {
		LOG_ERR("the join server's MAC keys not taken (%d)", err);
		return err;
	}
	/* Settings come by the configuration data (node_cfg.c): one
	 * in an update is not taken. */
	return 0;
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
