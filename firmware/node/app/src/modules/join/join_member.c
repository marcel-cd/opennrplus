// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The membership (join_client.h, join_priv.h): taken from a Join
 * Response, applied at boot, forgotten on request. The MAC keys never
 * reach the log (key check values only).
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/join/edhoc.h>
#include <onrp/mac/core.h>

#include "join_client.h"
#include "join_priv.h"
#include "node_mac.h"
#include "node_mac_store.h"

LOG_MODULE_DECLARE(join, CONFIG_APP_LOG_LEVEL);

bool join_member_get(struct join_membership *out)
{
	return join_store_get(out);
}

void join_member_fp(const struct join_membership *m, char out[33])
{
	uint8_t fp[ONRP_EDHOC_FINGERPRINT_LEN];

	out[0] = '\0';
	if (onrp_edhoc_fingerprint(m->x, m->y, fp) == 0) {
		for (size_t i = 0; i < sizeof(fp); i++) {
			(void)snprintf(&out[2 * i], 3, "%02x", fp[i]);
		}
	}
}

void join_member_resume(void)
{
	struct join_membership m;

	if (join_store_get(&m)) {
		(void)node_mac_long_id_set(m.long_rd_id);
		(void)node_mac_network_id_set(m.network_id);
	} else {
		(void)node_mac_long_id_set(0);
		/* a search may have taken another network's (5.2c) */
		(void)node_mac_network_id_set(CONFIG_ONRP_NODE_NETWORK_ID);
	}
	if (node_mac_have_keys()) {
		(void)node_mac_start(ONRP_MAC_ROLE_PT);
	}
}

void join_member_take(const struct onrp_pledge *p)
{
	const struct onrp_cojp_resp *r = onrp_pledge_response(p);
	struct join_membership m = {.network_id = r->network_id,
				    .long_rd_id = r->long_rd_id,
				    .report_interval_s = r->report_interval_s};
	char fp[33], kcv[NODE_MAC_KCV_STR_LEN] = "-";
	int err = onrp_pledge_network_key(p, m.x, m.y);

	(void)node_mac_stop();
	if (err == 0) {
		err = node_mac_keys_set_index(r->key_index, r->mac_cipher_key, r->mac_integrity_key);
	}
	if (err == 0) {
		err = node_mac_store_keys_save();
	}
	if (err == 0) {
		err = join_store_save(&m);
	}
	if (err == 0 && onrp_pledge_oscore(p) != NULL) {
		/* the join server's Parameter Updates come over it (5.5) */
		err = join_osc_save(onrp_pledge_oscore(p));
	}
	if (err) {
		LOG_ERR("joined, but not stored (%d): 'join start' again", err);
	}
	join_member_fp(&m, fp);
	(void)node_mac_keys_kcv(kcv);
	LOG_INF("joined network 0x%08x as Long RD ID 0x%04x; the network's key %s pinned, "
		"MAC keys Key Index %u, KCV %s", m.network_id, m.long_rd_id, fp, r->key_index, kcv);
	join_member_resume();
}

int join_client_init(void)
{
	struct join_membership m;
	char fp[33];
	int err = join_store_init();

	if (join_store_get(&m)) {
		(void)node_mac_long_id_set(m.long_rd_id);
		join_member_fp(&m, fp);
		LOG_INF("member of network 0x%08x as Long RD ID 0x%04x, the network's key %s%s",
			m.network_id, m.long_rd_id, fp,
			node_mac_store_have_keys() ? "" : " — but no MAC keys: 'join start'");
	} else {
		LOG_INF("no network joined: the button or 'join start'");
	}
	(void)join_button_init();
	return err;
}

uint32_t join_client_report_interval_s(void)
{
	struct join_membership m;

	return join_store_get(&m) ? m.report_interval_s : 0U;
}

bool join_client_member(void)
{
	struct join_membership m;

	return join_store_get(&m);
}

uint32_t join_client_network_id(uint32_t fallback)
{
	struct join_membership m;

	return join_store_get(&m) ? m.network_id : fallback;
}

int join_client_forget(void)
{
	struct join_client_info info;
	int err;

	join_client_info(&info);
	if (info.running) {
		return -EBUSY;
	}
	(void)node_mac_stop();
	err = join_store_clear();
	(void)join_osc_clear();
	node_mac_keys_clear();
	if (err == 0 || err == -ENOENT) {
		err = node_mac_store_keys_clear();
	}
	(void)node_mac_long_id_set(0);
	(void)node_mac_network_id_set(CONFIG_ONRP_NODE_NETWORK_ID);
	LOG_INF("left the network: keys, IDs and the pinned key forgotten");
	return err == -ENOENT ? 0 : err;
}
