// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The sink: what only a gateway's radio does with the node. A sink is a
 * node set up with the role ONRP_NODE_ROLE_SINK; it is set up, started and
 * sends as every node (<onrp/node.h>) and, beside that, opens joining,
 * sends to all, sets the network's configuration data and controls the
 * update. Its keys and settings: <onrp/node_net.h>, included here.
 * doc/gateway/sink-api.org is made from the documentation comments (make
 * -C doc api): no plan numbers or rule IDs in those.
 */

#ifndef ONRP_SINK_H_
#define ONRP_SINK_H_

#include <onrp/node.h>
#include <onrp/node_net.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Joining */

/**
 * Lets new devices join for a time. The routers follow. Kept across a
 * stop and start.
 *
 * @param n        The sink.
 * @param seconds  How long; `ONRP_MAC_JOIN_UNTIL_CLOSED`: until closed;
 *                 0: closes it.
 * @return 0, or `-EINVAL` when not the sink.
 */
int onrp_sink_join_open(struct onrp_node *n, uint32_t seconds);

/** @name Messages to all */

/**
 * Opens the broadcast window: a short part of every frame in which the
 * nodes listen for a message to all. Each child is told on its own, and
 * the routers pass the window and its messages on. Open it before
 * `onrp_sink_broadcast()`; a listening node spends about a tenth of the
 * time receiving, so close it when done.
 *
 * @param n        The sink.
 * @param members  The children to tell, by Long RD ID; NULL: every child,
 *                 later ones too.
 * @param count    How many are named.
 * @return 0 when open.
 * @retval -EINVAL  No cell runs.
 * @retval -ENOSPC  No room in the frame for a window.
 */
int onrp_sink_broadcast_open(struct onrp_node *n, const uint32_t *members, size_t count);

/**
 * Sends one message to every node, once into each cell's broadcast window
 * down the tree (QoS 0). A node gets it in its `data` hook from
 * `ONRP_NODE_BACKEND` with `broadcast` set. A node that missed it is not
 * sent it again.
 *
 * @param n     The sink.
 * @param ep    The endpoint.
 * @param data  The message's octets; copied.
 * @param len   How many, up to `onrp_sink_broadcast_max()`.
 * @return A handle (> 0) for the `sent` hook; delivered there means it
 *         went out into the window, not that a node has it.
 * @retval -EAGAIN    No window is open (`onrp_sink_broadcast_open()`).
 * @retval -ENOBUFS   Four wait already; the next `sent` makes room.
 * @retval -EMSGSIZE  Longer than `onrp_sink_broadcast_max()`.
 * @retval -EPERM     The `before_send` hook refused.
 * @retval -EINVAL    Not the sink.
 */
int onrp_sink_broadcast(struct onrp_node *n, uint16_t ep, const void *data, size_t len);

/**
 * The longest message `onrp_sink_broadcast()` takes now: it must fit one
 * radio block, so fewer octets while a child's link is slower.
 *
 * @param n   The sink.
 * @param ep  The endpoint.
 * @return The length in octets; 174 with the default settings.
 */
size_t onrp_sink_broadcast_max(struct onrp_node *n, uint16_t ep);

/**
 * Closes the broadcast window: each child is told the end.
 *
 * @param n  The sink.
 * @return 0, or `-EINVAL` when no cell runs.
 */
int onrp_sink_broadcast_close(struct onrp_node *n);

/**
 * Reads the broadcast window's state: open or not, the children told of
 * it and in it, messages waiting and sent.
 *
 * @param n   The sink.
 * @param st  Filled with the state (`<onrp/mac/win.h>`).
 * @return 0, or `-EINVAL`.
 */
int onrp_sink_broadcast_status(struct onrp_node *n, struct onrp_mac_win_status *st);

/** @name Configuration data */

/**
 * Sets an item of the network's configuration data. Every node gets it
 * hop by hop and hears of it in its `config_data` hook; each change has a
 * new number.
 *
 * @param n     The sink.
 * @param ep    The item's endpoint.
 * @param data  The item's octets.
 * @param len   How many; 0 removes the item.
 * @return 0 when set.
 * @retval -EINVAL  Not the sink.
 * @retval -ENOSPC  Too much data (`ONRP_CDD_DATA_MAX`).
 */
int onrp_sink_config_data_set(struct onrp_node *n, uint16_t ep, const void *data, size_t len);

/**
 * Sets the number the next change continues from. The sink's host gives
 * it after a restart, so the nodes see a newer change as newer.
 *
 * @param n    The sink.
 * @param seq  The number.
 * @return 0, or `-EINVAL`.
 */
int onrp_sink_config_data_seq_set(struct onrp_node *n, uint8_t seq);

/** @name Software update */

/**
 * Sets the update's control, which every node hears: which file and what
 * to do with it.
 *
 * @param n    The sink.
 * @param ctl  The process, the file's ID and length, and the action: 1
 *             distribute, 2 take into use, 3 take into use after the
 *             delay, 0 stop.
 * @return 0, or `-EINVAL`.
 */
int onrp_sink_update_control(struct onrp_node *n, const struct onrp_ota_ctl *ctl);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_SINK_H_ */
