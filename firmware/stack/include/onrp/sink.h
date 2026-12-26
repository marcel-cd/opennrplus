// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The sink: what only a gateway's radio does with the node. A sink is a
 * node set up with the role ONRP_NODE_ROLE_SINK; it is set up, started and
 * sends as every node (<onrp/node.h>) and, beside that, opens joining,
 * sends to all, sets the network's configuration data, controls the
 * update and hands messages between nodes on to other gateways. Its keys and settings: <onrp/node_net.h>, included here.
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

/** The `seconds` of `onrp_sink_join_open()` that keep joining open until it is closed. */
#define ONRP_SINK_JOIN_UNTIL_CLOSED UINT32_MAX

/**
 * Lets new devices join, for a time. While joining is open the sink's
 * beacons say so, the routers' follow, and a device's `onrp_node_join()`
 * finds the network. While it is closed a device without the network's
 * keys is refused; a join that has begun goes on to its end. Joining is
 * closed after `onrp_node_init()`; what is set here stays across a stop
 * and start.
 *
 * @param node     The sink.
 * @param seconds  The time joining stays open, in seconds from now; a
 *                 later call replaces the time.
 *                 `ONRP_SINK_JOIN_UNTIL_CLOSED`: until it is closed. 0:
 *                 closes it now.
 * @return 0, or `-EINVAL` when `node` is NULL, not set up or not the sink.
 */
int onrp_sink_join_open(struct onrp_node *node, uint32_t seconds);

/**
 * Sends a message of the join to a device that is joining.
 *
 * It goes to the device's radio link with this sink, without security: the
 * join protocol protects its messages itself. Nothing else can be sent to
 * a device that is joining, and `onrp_node_send()` never uses such a link.
 * What became of the message comes to the `sent` hook, as after
 * `onrp_node_send()`.
 *
 * @param node The sink's node.
 * @param to The device's Long RD ID: `from` of the message with `join` set
 *        that this one answers.
 * @param data The message's bytes. They are copied.
 * @param len Their number, 1 up to 1500.
 * @return The message's number (1 or more), for the `sent` hook.
 * @retval -EPERM No device with that ID is joining at this sink now: its
 *         link ended. Nothing to do: it asks again when it comes back.
 * @retval -EAGAIN The radio is not started. Send again once it runs.
 * @retval -ENOBUFS Too many messages wait, or too many for this device.
 *         Send again later, after a `sent` hook.
 * @retval -EMSGSIZE The message is longer than 1500 bytes.
 * @retval -ENOENT The CoJP endpoint (`ONRP_CVG_EP_COJP`) is not among the
 *         endpoints given to `onrp_node_init()`.
 * @retval -EINVAL `node` is not a started sink's, or `data` is NULL.
 */
int onrp_sink_join_send(struct onrp_node *node, uint32_t to, const void *data, size_t len);

/** @name Messages to all */

/** The longest message `onrp_sink_broadcast()` takes: its length in bytes. */
#define ONRP_SINK_BROADCAST_LEN_MAX 200U

/**
 * Sends one message to every node of the network. The sink hands it to
 * each of its children in that child's own link, and every node hands it
 * on to its own children: a node that sleeps gets it at its next
 * wake-up, and each link confirms it. A node gets it in its `received` hook,
 * from `ONRP_NODE_BACKEND` with `broadcast` set, when it declared the
 * endpoint; it hands it on either way.
 *
 * It is one message, not a setting: a node that joins later does not get
 * it (for that: `onrp_sink_config_data_set()`), and a node whose parent
 * cannot reach it within 60 seconds misses it, with the nodes behind it.
 *
 * Each node holds 2 messages to all at a time. Send the next one after
 * the `sent` hook reported the one before: a router that gets a third
 * while two still wait for children that sleep drops the oldest for
 * those.
 *
 * @param node  The sink, started.
 * @param endpoint An endpoint of the sink's `endpoints`. A node's app
 *              gets the message only when it declared the same one.
 * @param data  The message to send: any bytes, in the app's own format.
 *              It is copied before the call returns.
 * @param len   The length of the message in bytes, 1 to 200
 *              (`ONRP_SINK_BROADCAST_LEN_MAX`).
 * @return A handle (> 0). The `sent` hook reports it once, when every
 *         child of the sink has it or was given up: `delivered` true
 *         when all of them confirmed it. That says nothing about the
 *         nodes behind them.
 * @retval -EINVAL    `node` is NULL, not set up or not the sink; `data` is
 *                    NULL.
 * @retval -ENOENT    `endpoint` is not in the sink's `endpoints`.
 * @retval -EMSGSIZE  The message is empty (`len` 0) or longer than
 *                    `ONRP_SINK_BROADCAST_LEN_MAX`.
 * @retval -EAGAIN    The sink does not run, or no node has joined it:
 *                    nobody to give it to.
 * @retval -ENOBUFS   Two are on their way already: send again after the
 *                    next `sent`.
 * @retval -EPERM     The `before_send` hook refused it.
 */
int onrp_sink_broadcast(struct onrp_node *node, uint16_t endpoint, const void *data, size_t len);

/** @name Configuration data */

/** The longest item `onrp_sink_config_data_set()` takes: its length in bytes. */
#define ONRP_SINK_CONFIG_DATA_LEN_MAX   255U
/** The most bytes all items of the configuration data hold together. */
#define ONRP_SINK_CONFIG_DATA_TOTAL_MAX 256U
/** The most items the configuration data holds. */
#define ONRP_SINK_CONFIG_DATA_ITEMS_MAX 4U

/**
 * Sets an item of the network's configuration data: bytes every node
 * gets, hop by hop, and holds. A node hears of it in its `config_data`
 * hook and reads it with `onrp_node_config_data_get()`; a node that joins
 * later gets it too. Every call is a change: each node fetches the data
 * again.
 *
 * The sink does not keep the data across a restart: set it again after
 * every start. The nodes then fetch it once more.
 *
 * @param node  The sink.
 * @param endpoint The endpoint that names the item. Setting one that exists
 *              replaces it.
 * @param data  The item's content: any bytes. It is copied before the call
 *              returns. NULL only with `len` 0.
 * @param len   The length of the item's content in bytes, 0 to 255
 *              (`ONRP_SINK_CONFIG_DATA_LEN_MAX`); 0 removes the item. All
 *              items together hold up to 256 bytes
 *              (`ONRP_SINK_CONFIG_DATA_TOTAL_MAX`), in up to 4 items
 *              (`ONRP_SINK_CONFIG_DATA_ITEMS_MAX`).
 * @return 0 when set.
 * @retval -EINVAL  `node` is NULL, not set up or not the sink; `len` over
 *                  255, or `data` NULL with a `len`.
 * @retval -ENOSPC  A fifth item, or more bytes than fit.
 */
int onrp_sink_config_data_set(struct onrp_node *node, uint16_t endpoint, const void *data,
			      size_t len);

/**
 * Gives the network's settings to every node: the sink puts them into its
 * configuration data, each parent passes them on to its children, and
 * each node runs them on top of the values it was built with and keeps
 * them across a restart. A node that joins later, or comes back after it
 * was off, gets them from its parent too. The radio channel is not taken:
 * a node keeps its app's or its parent's. What travels are the fields in
 * which they differ from the values the sink was built with; a node puts
 * them on top of the values it was built with, so build the network's
 * firmware with one settings file (`firmware/conf/<name>.conf`).
 *
 * The sink itself does not run them: give them to its own MAC as before.
 * Call it after every start and after every change; the same settings
 * again change nothing. A node runs a `version` once: another version
 * replaces it; settings it refuses (a value out of range) it keeps out
 * until another version comes. Version 0 is run whenever it comes.
 *
 * @param node The sink.
 * @param cfg  The settings, as the sink's MAC runs them (`struct
 *             onrp_mac_cfg`); `cfg->version` names them.
 * Not reentrant: one caller at a time.
 *
 * @return 1 when given (the configuration data has a new number; a sink
 *         whose host counts the changes sets its own with
 *         `onrp_node_cdd_seq_set()`), 0 when the same ones were already.
 * @retval -EINVAL   `node` is NULL, not set up or not the sink; `cfg` NULL.
 * @retval -EMSGSIZE They encode to more than an item holds (255 bytes).
 * @retval -ENOSPC   They do not fit beside the other items of the
 *                   configuration data (256 bytes in all).
 * @retval -ENOTSUP  The stack is built without the settings' protobuf
 *                   (`CONFIG_ONRP_MAC_CONFIG_PB`).
 */
int onrp_sink_settings_share(struct onrp_node *node, const struct onrp_mac_cfg *cfg);

/** @name Software update */

/**
 * Starts, changes or stops a software update of the network: which file,
 * and what the nodes do with it. One call: every node hears of it hop by
 * hop, one that joins later too, and the nodes fetch the file from their
 * parent, the sink's children from the sink.
 *
 * The file must be in the sink's store (`update_store` of
 * `struct onrp_node_cfg`, a `struct onrp_ota_store`) when this is called:
 * the sink reads and checks it, then gives it to its children. The
 * sink's `update` hook reports `ONRP_OTA_EVT_COMPLETE` when the check is
 * done, `ONRP_OTA_EVT_FAILED` when the check sum is wrong or the store
 * cannot be read. A file with another ID or length than the control
 * names is given to nobody.
 *
 * A control with another `process_id`, `image_id` or `image_len` ends
 * what ran and starts anew. One that changes only the `action` goes on
 * with the file the nodes have: distribute first, take into use later.
 * The sink does not keep the control across a restart: call this again
 * after every start, with the same control.
 *
 * @param node The sink.
 * @param control The update, a `struct onrp_ota_ctl`; copied before the call
 *             returns.
 * @return 0 when the nodes are told and, unless the action is
 *         `ONRP_OTA_ACTION_NONE`, the check of the file began.
 * @retval -EINVAL  `control` is NULL or its `action` is over 2; `node` is
 *                  NULL, not set up or not the sink.
 * @retval -ENODEV  The sink has no store: nothing is set.
 * @retval -EFBIG   The file is longer than the store holds: nothing is
 *                  set.
 * @retval -ENOSPC  The configuration data, which carries the control, has
 *                  no room for it (`onrp_sink_config_data_set()`).
 */
int onrp_sink_update_control(struct onrp_node *node, const struct onrp_ota_ctl *control);

/** @name Nodes under other gateways */

/**
 * Says whether nodes under other gateways of the network are reached
 * through this gateway: by its host and the cloud. Off after
 * `onrp_node_init()`; what is set stays across a stop and start.
 *
 * Off, a message from a node to a node the sink has no way to (neither
 * its own child nor registered under it) goes down the sink's own tree,
 * to every node. On, it goes to the sink's `received` hook instead, `to`
 * set to that node and `num` to the sender's number; `hops` and
 * `delay_ms` are the way up's. Hand it on to the gateway that heard that
 * node last; its sink sends it down with `onrp_sink_send_from()`. With
 * QoS 1, tell the sender what became of it with `onrp_sink_tell()`. A
 * sender that hears nothing gives up after its 5 minutes and a minute
 * (`cvg.arq_life_ms` and `ONRP_NODE_PEER_GRACE_MS`): not delivered.
 *
 * @param node The sink.
 * @param on   true while the host has a cloud to hand such messages to.
 * @return 0, or `-EINVAL` when `node` is NULL, not set up or not the sink.
 */
int onrp_sink_other_gateways_set(struct onrp_node *node, bool on);

/**
 * Sends a node's message that came from under another gateway down to
 * its destination under this one, as from that node: what the other
 * sink's `received` hook got, `to` set. The destination's app gets it
 * with `from` the sender, `hops` the hops up there and down here,
 * `delay_ms` the whole way's.
 *
 * Its 5 minutes (`cvg.arq_life_ms`) count from the sender's
 * `onrp_node_send()`: `delay_ms` is the time it has been on its way so
 * far, the way up and every hold since added; the way down gets what is
 * left. The `sent` hook names the handle: with QoS 1 delivered when the
 * destination confirmed it, not delivered when it did not within what
 * was left; with QoS 0 delivered when the first hop took it. Tell the
 * other gateway, whose sink tells the sender (`onrp_sink_tell()`).
 *
 * @param node The sink.
 * @param msg  The message: `from` the sender's and `to` the
 *             destination's Long RD ID (neither 0 nor 0xFFFFFFFE or
 *             higher, not the same, `to` not the sink's own),
 *             `endpoint`, `qos` (0 or 1), `num` (not used here), `hops`,
 *             `delay_ms` (`ONRP_NODE_DELAY_UNKNOWN` when not known: the
 *             way down then has its full 5 minutes), `data` and `len`.
 *             The data is copied before the call returns. A destination
 *             the sink has no way to is sent down its whole tree.
 * @return A handle, 1 or higher, named by the `sent` hook later; a
 *         negative errno when the message was not taken, no `sent`
 *         follows then.
 * @retval -EINVAL    A field above is not as said, `data` is NULL with a
 *                    `len`; `node` is NULL, not set up or not the sink.
 * @retval -EMSGSIZE  `len` over 1488 (`ONRP_NODE_PEER_MAX`).
 * @retval -ETIMEDOUT `delay_ms` has reached the 5 minutes: not delivered.
 * @retval -EAGAIN    The sink is not running. Not delivered, or send it
 *                    again once it runs, while its time lasts.
 * @retval -ENOBUFS   No buffer is free. Send it again after the next
 *                    `sent`, while its time lasts.
 */
int onrp_sink_send_from(struct onrp_node *node, const struct onrp_node_msg *msg);

/**
 * Tells a node under this sink what became of its QoS 1 message to a node
 * under another gateway: what that gateway's `sent` hook said for its
 * `onrp_sink_send_from()`, or not delivered when the message could not
 * be handed on. The node's `sent` hook then says the same. The sink sends
 * it to the node with QoS 1, again a second later when it found no
 * buffer.
 *
 * @param node      The sink.
 * @param to        The sender's Long RD ID: `from` of the message.
 * @param num       `num` of the message, as the sink's `received` hook
 *                  had it.
 * @param delivered true: the destination confirmed it.
 * @return 0 when it is on its way.
 * @retval -EINVAL  `to` is 0, 0xFFFFFFFE or higher or the sink's own;
 *                  `node` is NULL, not set up or not the sink.
 * @retval -EAGAIN  The sink is not running: the sender gives up by
 *                  itself after its time.
 * @retval -ENOBUFS The sink has 8 messages between nodes on their way
 *                  (`ONRP_NODE_PEER_WAY`): try again a second later.
 */
int onrp_sink_tell(struct onrp_node *node, uint32_t to, uint16_t num, bool delivered);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_SINK_H_ */
