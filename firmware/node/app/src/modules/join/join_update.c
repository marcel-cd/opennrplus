// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's Parameter Update (plan 5.5, doc/architecture.org K2): the
 * join server sends the next MAC key pair over the OSCORE context of the
 * join. Opened, the context is stored first (its replay window), then
 * the pair: the node seals with it from now on — the gateway opens with
 * it already — and keeps the old one; then the 2.04 goes back. Keys only
 * as key check values in the log.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>

#include "join_priv.h"
#include "node_data.h"
#include "node_mac.h"
#include "node_mac_store.h"

LOG_MODULE_DECLARE(join, CONFIG_APP_LOG_LEVEL);

void join_member_on_cojp(const uint8_t *data, size_t len)
{
	static struct onrp_oscore o;
	static uint8_t out[ONRP_COJP_MSG_MAX];
	struct onrp_cojp_update u;
	char kcv[NODE_MAC_KCV_STR_LEN] = "-";
	size_t n = 0;
	int err;

	if (!join_osc_get(&o)) {
		LOG_WRN("a message from the join server, but no context of the join: dropped");
		return;
	}
	err = onrp_member_update_serve(&o, data, len, &u, out, sizeof(out), &n);
	if (err) {
		LOG_WRN("a message from the join server not taken (%d)", err);
		onrp_oscore_wipe(&o);
		return;
	}
	err = join_osc_save(&o);
	onrp_oscore_wipe(&o);
	if (err == 0) {
		err = node_mac_keys_next(u.key_index, u.mac_cipher_key, u.mac_integrity_key);
	}
	memset(&u, 0, sizeof(u));
	if (err == 0) {
		err = node_mac_store_keys_save();
	}
	if (err) {
		LOG_ERR("the join server's MAC keys not taken (%d)", err);
		return;
	}
	(void)node_mac_keys_kcv(kcv);
	LOG_INF("MAC keys from the join server: Key Index %d (KCV %s), sealing with it",
		node_mac_keys_index(), kcv);
	err = node_data_send(ONRP_CVG_EP_COJP, out, n);
	if (err < 0) {
		LOG_WRN("its answer not sent (%d): the join server asks again", err);
	}
}
