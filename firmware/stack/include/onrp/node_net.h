// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network's keys and settings on a device. A node gets both by joining
 * and from its parent; a sink gets them from its host, with these. Part of
 * <onrp/sink.h>, which includes it; its documentation comments are in
 * doc/gateway/sink-api.org.
 */

#ifndef ONRP_NODE_NET_H_
#define ONRP_NODE_NET_H_

#include <onrp/node_types.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_node;

/** @name Settings */

/**
 * Gives the device new settings: checked, passed to the running node at
 * once and kept across a restart. The sink gets them from its host; a
 * node takes what it needs from its parent.
 *
 * @param n    The node.
 * @param cfg  The settings.
 * @param why  Set to the reason when a value is refused; may be NULL.
 * @return 0 when taken, `-EINVAL` when a value is outside its safe range.
 */
int onrp_node_settings_set(struct onrp_node *n, const struct onrp_mac_cfg *cfg, const char **why);

/** @name Keys */

/** One of the node's MAC key pairs, as `onrp_node_keys_info()` gives it: never the keys themselves. */
struct onrp_node_key_info {
	uint8_t index;            /**< Its Key Index, 0 to 3. */
	bool seals;               /**< The node seals what it sends with this pair. */
	uint8_t kcv_cipher[3];    /**< The cipher key's check value: AES-128 of zeros, 3 octets. */
	uint8_t kcv_integrity[3]; /**< The integrity key's check value. */
};

/**
 * Gives the node a pair of MAC keys. It opens what arrives under this pair
 * from now on. The node holds up to two pairs and keeps them across
 * restarts; the first pair also seals. A new pair replaces the one under
 * its Key Index, else the one that does not seal. A node gets its keys by
 * joining: the sink gets them from its host, with this.
 *
 * @param n          The node.
 * @param index      The pair's Key Index, 0 to 3.
 * @param cipher     The cipher key, 16 octets.
 * @param integrity  The integrity key, 16 octets.
 * @return 0, or `-EINVAL`.
 */
int onrp_node_keys_set(struct onrp_node *n, uint8_t index, const uint8_t cipher[16],
		       const uint8_t integrity[16]);

/**
 * Seals with this pair from now on. The backend decides when: once every
 * node has the new pair.
 *
 * @param n      The node.
 * @param index  The pair's Key Index.
 * @return 0, or `-ENOENT` when it holds no such pair.
 */
int onrp_node_keys_use(struct onrp_node *n, uint8_t index);

/**
 * Forgets a pair.
 *
 * @param n      The node.
 * @param index  The pair's Key Index.
 * @return 0 when forgotten.
 * @retval -EBUSY   It is the pair that seals.
 * @retval -ENOENT  It holds no such pair.
 */
int onrp_node_keys_drop(struct onrp_node *n, uint8_t index);

/**
 * Forgets every pair, while the node is stopped.
 *
 * @param n  The node.
 * @return 0, or `-EBUSY` when the node runs.
 */
int onrp_node_keys_clear(struct onrp_node *n);

/**
 * Reads one of the pairs the node holds: its Key Index, whether it seals,
 * and the keys' check values.
 *
 * @param n    The node.
 * @param i    Which of the pairs it holds: 0 or 1.
 * @param out  Filled with the pair's info.
 * @return 0, or `-ENOENT` when there is none.
 */
int onrp_node_keys_info(struct onrp_node *n, unsigned int i, struct onrp_node_key_info *out);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_NET_H_ */
