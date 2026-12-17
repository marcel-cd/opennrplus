// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update file's store: the platform's (external flash on a node, the
 * host's flash behind a gateway's radio), and how a node is told what its
 * store holds. A Zephyr node has one (src/node/zephyr/update/); a
 * gateway's radio gives its own. Part of <onrp/sink.h> and <onrp/node.h>;
 * its documentation comments are in doc/gateway/sink-api.org (make -C doc
 * api): no plan numbers or rule IDs in those.
 */

#ifndef ONRP_OTA_STORE_H_
#define ONRP_OTA_STORE_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_node;

/** @name Software update */

/**
 * Where a device keeps the update file: five functions of the platform,
 * given as `update_store` of `struct onrp_node_cfg`. A node on Zephyr has
 * one (its external flash). A gateway's radio of your own gives one that
 * reads the file from its host: the sink only reads, so its `write` and
 * `erase` return `-ENOTSUP`.
 *
 * The store holds one file, from offset 0. The node calls these functions
 * with its lock held: return fast, and call no function of the node from
 * them.
 */
struct onrp_ota_store {
	/** The longest file the store holds, in bytes. A longer one is refused. */
	uint32_t (*capacity)(void *ctx);
	/**
	 * Reads `len` bytes at `offset` into `buf`; `len` is up to 1024, and
	 * one read runs at a time. Return `len` when read at once. Return
	 * `-EINPROGRESS` to answer later (a host asked over a link): `buf`
	 * stays valid until `onrp_node_update_read_done()`. Another negative
	 * value: the read failed and is tried again.
	 */
	int (*read)(void *ctx, uint32_t offset, uint8_t *buf, size_t len);
	/**
	 * Writes `len` bytes at `offset`; each byte is written once after an
	 * `erase`. Return 0. `-EBUSY`: not now, the block is asked again.
	 * Another negative errno ends the transfer (`ONRP_OTA_WHY_STORE`).
	 * Never called on a sink.
	 */
	int (*write)(void *ctx, uint32_t offset, const uint8_t *data, size_t len);
	/**
	 * Makes room for a new file of `file_len` bytes; the old one goes. Return
	 * 0, or a negative errno: the transfer ends (`ONRP_OTA_WHY_STORE`).
	 * Never called on a sink.
	 */
	int (*erase)(void *ctx, uint32_t file_len);
	/**
	 * Optional, NULL: any amount. The number of bytes `write` takes now, for a
	 * store that writes from a buffer; the node asks its parent for no
	 * more than that.
	 */
	uint32_t (*room)(void *ctx);
	void *ctx; /**< A pointer of the platform's own, passed to every function of the store. */
};

/**
 * Gives the node its store after it was set up, in place of `update_store`
 * of `struct onrp_node_cfg`.
 *
 * @param node The node.
 * @param store The store; copied. NULL: none, the node takes part in no
 *           update.
 * @return 0, or `-EINVAL` when `node` is NULL or not set up.
 */
int onrp_node_update_store(struct onrp_node *node, const struct onrp_ota_store *store);

/**
 * Tells the node that its store holds a whole update file now. The node
 * reads it through the store, checks its header and check sum, and from
 * then on passes it on to its children when the update's control names
 * this file. `onrp_sink_update_control()` does this itself: call it only
 * when the file came into the store after that call. The `update` hook
 * reports the result: `ONRP_OTA_EVT_COMPLETE`, or `ONRP_OTA_EVT_FAILED`
 * when the file does not check or the store cannot be read ten times in
 * a row.
 *
 * @param node   The node.
 * @param file_len The update file's length in bytes: its header of 24
 *               bytes and the image.
 * @return 0 when the check began.
 * @retval -ENODEV  The node has no store.
 * @retval -EINVAL  `file_len` is under 8 or over the store's `capacity`; `node`
 *                  is NULL or not set up.
 */
int onrp_node_update_hold(struct onrp_node *node, uint32_t file_len);

/**
 * Ends a read the store answered with `-EINPROGRESS`. Call it from
 * another thread than the one inside `read`, once for each such read; a
 * call without one waiting does nothing.
 *
 * @param node    The node.
 * @param result  The bytes read into the read's `buf`, which must be the
 *                `len` asked for; or a negative errno: the read failed
 *                and is tried again.
 */
void onrp_node_update_read_done(struct onrp_node *node, int result);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_OTA_STORE_H_ */
