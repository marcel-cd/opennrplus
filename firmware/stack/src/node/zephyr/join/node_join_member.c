// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's membership (<onrp/node_join.h>): taken from a
 * Join Response, the node as it was after a join that did not end so.
 * The MAC keys never reach the log; their check values do.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>

#include <onrp/join/edhoc.h>
#include <onrp/node_id.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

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

int join_keys_alone(struct onrp_node *n, uint8_t index, const uint8_t c[16], const uint8_t i[16])
{
	int err = onrp_node_keys_set(n, index, c, i);

	err = err ? err : onrp_node_keys_use(n, index);
	for (uint8_t k = 0; err == 0 && k < 4U; k++) {
		if (k != index) {
			(void)onrp_node_keys_drop(n, k); /* -ENOENT: none there */
		}
	}
	return err;
}

/* The sealing pair's check values, "cccccc/iiiiii". */
static void kcv(struct onrp_node *n, char out[14])
{
	struct onrp_node_key_info k;

	strcpy(out, "-");
	for (unsigned int i = 0; onrp_node_keys_info(n, i, &k) == 0; i++) {
		if (k.seals) {
			(void)snprintf(out, 14, "%02x%02x%02x/%02x%02x%02x", k.kcv_cipher[0],
				       k.kcv_cipher[1], k.kcv_cipher[2], k.kcv_integrity[0],
				       k.kcv_integrity[1], k.kcv_integrity[2]);
		}
	}
}

void join_member_resume(struct onrp_node *n)
{
	struct join_membership m;
	struct onrp_node_key_info k;

	if (join_store_get(&m)) {
		(void)onrp_node_identity_set(n, m.long_rd_id, m.network_id);
	} else {
		/* a search may have taken another network's */
		(void)onrp_node_identity_set(n, onrp_node_id_temp_long_id(), n->cfg.network_id);
	}
	if (onrp_node_keys_info(n, 0, &k) == 0 && !node_join_auto_halted()) {
		(void)onrp_node_start_plain(n);
	}
}

void join_member_take(struct onrp_node *n, const struct onrp_pledge *p)
{
	const struct onrp_cojp_resp *r = onrp_pledge_response(p);
	struct join_membership m = {.network_id = r->network_id,
				    .long_rd_id = r->long_rd_id,
				    .report_interval_s = r->report_interval_s};
	char fp[33], k[14];
	int err = onrp_pledge_network_key(p, m.x, m.y);

	(void)onrp_node_stop_plain(n);
	if (err == 0) { /* the node keeps them (CONFIG_ONRP_NODE_STORE) */
		err = join_keys_alone(n, r->key_index, r->mac_cipher_key, r->mac_integrity_key);
	}
	if (err == 0) {
		err = join_store_save(&m);
	}
	if (err == 0 && onrp_pledge_oscore(p) != NULL) {
		/* the join server's Parameter Updates come over it (K2) */
		err = join_osc_save(onrp_pledge_oscore(p));
	}
	if (err) {
		LOG_ERR("joined, but not stored (%d): join again", err);
	}
	join_member_fp(&m, fp);
	kcv(n, k);
	LOG_INF("joined network 0x%08x as Long RD ID 0x%04x; the network's key %s pinned, "
		"MAC keys Key Index %u, KCV %s", m.network_id, m.long_rd_id, fp, r->key_index, k);
	join_member_resume(n);
}
