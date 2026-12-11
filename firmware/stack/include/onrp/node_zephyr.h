// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node on Zephyr (CONFIG_ONRP_NODE, plan 4.5n-2): onrp_node_init()
 * brings the radio up and runs the node (<onrp/node.h>) on it.
 *
 *  - Radio: the nRF91's modem (onrp_phy_nrf91()), on cfg's Network ID, in
 *    the power profile of its role (doc/stack/mac.org: an FT immediate, a
 *    PT standby with LBT for its random access).
 *  - MAC instances on ports of the MAC's Zephyr shell (<onrp/mac/zephyr.h>),
 *    every input under the node's one lock; timers on the system work
 *    queue. A node that may route (CONFIG_ONRP_NODE_ROUTING) runs both
 *    instances on the radio's multiplexer, whose HARQ responder runs in
 *    an interrupt (plan 4.5g).
 *  - Hooks: on the node's own thread (CONFIG_ONRP_NODE_THREAD_*), from a
 *    queue of CONFIG_ONRP_NODE_EVT_QUEUE_LEN events; one that does not
 *    fit is dropped and counted (onrp_node_zephyr_drops()), the event
 *    hook's first.
 *  - Kept across restarts (CONFIG_ONRP_NODE_STORE): the MAC key pairs and
 *    the own cost in Zephyr's settings ("mac/keys", "mac/cost"), loaded at
 *    init, stored on every change. Never logged.
 *  - The update (CONFIG_ONRP_NODE_UPDATE, a member): the file's store in
 *    the external flash (the devicetree alias onrp-update-flash), the
 *    file taken into use and the new image confirmed by the node itself,
 *    the update key in the settings ("upd/key"), `update` on the shell
 *    (doc/stack/update.org, "On a Zephyr node (as built)").
 * One node per device.
 */

#ifndef ONRP_NODE_ZEPHYR_H_
#define ONRP_NODE_ZEPHYR_H_

#include <stdint.h>

#include <onrp/node.h>
#include <onrp/phy.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @name Set up */

/* A node's Network ID before it has a network (cfg network_id 0): both
 * parts non-zero, as the radio needs (TS 103 636-4 4.2.3.1); a join finds
 * the real one, a node that joined takes its own at init. */
#define ONRP_NODE_NETWORK_NONE 0x00000101U

/**
 * Sets the node up on Zephyr and brings the radio up: the nRF91's modem.
 * Call it once, from a thread (it blocks); then `onrp_node_start()`, or
 * `onrp_node_join()` for a device without a network. One node per device.
 * The hooks then run on the node's own thread
 * (`CONFIG_ONRP_NODE_THREAD_…`); the node keeps its keys, settings and
 * membership in Zephyr's settings.
 *
 * @param n    The node: a static object.
 * @param cfg  Its configuration; copied. The sink needs its `network_id`;
 *             a node has 0 until it joins.
 * @return 0 when set up, else the radio's error.
 * @retval -EALREADY  A node is set up already.
 * @retval -ENOTSUP   `may_route` without `CONFIG_ONRP_NODE_ROUTING`.
 * @retval -EINVAL    A wrong argument or configuration.
 */
int onrp_node_init(struct onrp_node *n, const struct onrp_node_cfg *cfg);

/* A tool of the app's that uses the radio while the node is stopped (a
 * measurement): every radio event goes to cb too, in the radio's event
 * thread — it ignores what is not its own. The app's before_start keeps
 * the node off while the tool runs. Returns the radio. */
struct onrp_phy *onrp_node_radio_tap(onrp_phy_evt_cb_t cb, void *user);

/* Events the node's thread could not take (queue full). */
uint32_t onrp_node_zephyr_drops(void);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NODE_ZEPHYR_H_ */
