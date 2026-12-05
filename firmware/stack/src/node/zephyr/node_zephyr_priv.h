// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The node on Zephyr, its files among themselves (plan 4.5n-2). */

#ifndef ONRP_NODE_ZEPHYR_PRIV_H_
#define ONRP_NODE_ZEPHYR_PRIV_H_

#include <onrp/node.h>

/* What the node keeps (keys, own cost): from the settings into the node
 * at init; to them on every change (the environment's kept, ctx = the
 * node). No-ops without CONFIG_ONRP_NODE_STORE. */
void node_zephyr_store_load(struct onrp_node *n);
void node_zephyr_store_save(void *ctx);

/* The identity's key pair (node_id_key.c, CONFIG_ONRP_NODE_JOIN): made
 * or loaded at init; the recorded EUI-64; for the join, the private key
 * and the credential (a CCS, kid = the EUI-64). */
#if defined(CONFIG_ONRP_NODE_JOIN)
int node_id_init(void);
/* The join (join/node_join.c): its place on the node; a member's stored
 * IDs to it (after the radio is up). */
int node_join_init(struct onrp_node *n);
bool node_id_rec_eui64(uint8_t out[8]);
int node_id_private(uint8_t sk[32]);
int node_id_cred(uint8_t *out, size_t cap);
#else
static inline bool node_id_rec_eui64(uint8_t out[8])
{
	(void)out;
	return false;
}
#endif

#endif /* ONRP_NODE_ZEPHYR_PRIV_H_ */
