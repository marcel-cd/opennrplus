// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 * Gives the device the network's settings: all of them at once, checked,
 * passed to the running node and kept across a restart. The sink gets
 * them from its host, at its start and with every change. A node needs no
 * call: it takes the network's values from its parent.
 *
 * Most values apply at once, the cell's periods from its next beacon and
 * `radio.channel` at the next start. A stopped device keeps them for its
 * start.
 *
 * @param node The node, set up.
 * @param settings The whole set, `struct onrp_mac_cfg` (`<onrp/mac/config.h>`);
 *             copied. Start from `onrp_mac_cfg_defaults()`, which fills in
 *             the build's values, and change what the host says. A
 *             `channel` in the node's own configuration other than 0 stays
 *             over `radio.channel`.
 * @param reason May be NULL. Set to a constant text that names the refused
 *             value (`"rach.cw_min_sig above rach.cw_max_sig"`), or to
 *             NULL when all are taken.
 * @return 0 when taken.
 * @retval -EINVAL  A value is outside its safe range or two do not go
 *                  together (`reason` says which): the old settings stay.
 *                  Or `node` or `settings` is NULL, or the node is not set up.
 */
int onrp_node_settings_set(struct onrp_node *node, const struct onrp_mac_cfg *settings,
			   const char **reason);

/** @name Keys */

/**
 * One of the pairs of network keys a device holds, as
 * `onrp_node_keys_info()` gives it: never the keys themselves.
 */
struct onrp_node_key_info {
	uint8_t key_index;        /**< The pair's Key Index, 0 to 3. */
	bool seals;               /**< The device seals what it sends with this pair. */
	/**
	 * The cipher key's check value: the first 3 bytes of AES-128 over 16
	 * zero bytes under the key. The same at the backend: the same key.
	 */
	uint8_t kcv_cipher[3];
	uint8_t kcv_integrity[3]; /**< The integrity key's check value, made the same way. */
};

/**
 * Gives the device a pair of the network's keys: one key that encrypts
 * and one that signs what the devices send each other (beacons go as plain
 * text, so that a new device can find the network). The backend makes them (16 random
 * bytes each) and the sink's host passes them on; a node gets them by
 * joining and needs no call.
 *
 * A device holds two pairs, so that keys can change while the network
 * runs: it opens what arrives under either and seals with one. The first
 * pair given seals; a later one only opens until `onrp_node_keys_use()`.
 * A pair given under a Key Index the device holds replaces that pair;
 * else it takes the free place; else it replaces the pair that does not
 * seal. The pairs are kept across a restart.
 *
 * @param node       The node; after `onrp_node_init()`, running or not.
 * @param key_index  The pair's Key Index, 0 to 3: the backend's number
 *                   for it, sent with every block so that the receiver
 *                   knows the pair.
 * @param cipher_key The cipher key, 16 bytes; copied.
 * @param integrity_key The integrity key, 16 bytes; copied.
 * @return 0, or `-EINVAL` when `key_index` is over 3 or `node`, `cipher_key` or
 *         `integrity_key` is NULL.
 */
int onrp_node_keys_set(struct onrp_node *node, uint8_t key_index, const uint8_t cipher_key[16],
		       const uint8_t integrity_key[16]);

/**
 * Seals with this pair from now on; the other pair still opens what
 * arrives. For a change of keys: give every device the new pair, then
 * call this on each (the backend decides when: a device without the pair
 * cannot open what is sealed with it), then drop the old pair.
 *
 * @param node   The node.
 * @param key_index The Key Index of a pair the device holds.
 * @return 0 when it seals with it.
 * @retval -ENOENT  The device holds no key pair with this index:
 *                  `onrp_node_keys_set()` first.
 * @retval -EINVAL  `node` is NULL.
 */
int onrp_node_keys_use(struct onrp_node *node, uint8_t key_index);

/**
 * Forgets one pair: what arrives sealed with it is refused from now on.
 *
 * @param node   The node.
 * @param key_index The pair's Key Index.
 * @return 0 when forgotten.
 * @retval -EBUSY   This is the pair that seals: `onrp_node_keys_use()` with
 *                  the other one first.
 * @retval -ENOENT  The device holds no key pair with this index.
 * @retval -EINVAL  `node` is NULL.
 */
int onrp_node_keys_drop(struct onrp_node *node, uint8_t key_index);

/**
 * Forgets every pair, in the device's store too: for a device that leaves
 * its network.
 *
 * @param node The node, stopped.
 * @return 0 when forgotten.
 * @retval -EBUSY   The node runs: `onrp_node_stop()` first.
 * @retval -EINVAL  `node` is NULL.
 */
int onrp_node_keys_clear(struct onrp_node *node);

/**
 * Reads one of the pairs the device holds: its Key Index, whether it
 * seals, and the keys' check values. To list them, call with 0, then 1.
 *
 * @param node The node.
 * @param position Which of the device's key pairs to read: 0 the first, 1 the
 *             second. This is not the Key Index.
 * @param info Where the pair's info is written.
 * @return 0 when filled.
 * @retval -ENOENT  The device holds no key pair number `position`.
 * @retval -EINVAL  `node` or `info` is NULL.
 */
int onrp_node_keys_info(struct onrp_node *node, unsigned int position,
			struct onrp_node_key_info *info);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_NET_H_ */
