// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node on Zephyr (CONFIG_ONRP_NODE): onrp_node_init()
 * brings the radio up and runs the node (<onrp/node.h>) on it.
 *
 *  - Radio: the nRF91's modem (onrp_phy_nrf91()), on cfg's Network ID, in
 *    the power profile of its role (doc/stack/mac.org: an FT immediate, a
 *    PT standby with LBT for its random access).
 *  - MAC instances on ports of the MAC's Zephyr shell (<onrp/mac/zephyr.h>),
 *    every input under the node's one lock; timers on the system work
 *    queue. A node that may route (CONFIG_ONRP_NODE_ROUTING) runs both
 *    instances on the radio's multiplexer, whose HARQ responder runs in
 *    an interrupt.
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
 * Sets the node up and brings the radio up (the nRF91's modem). The first
 * call of an app, once, from a thread: it blocks until the modem
 * answers. It does not start the node: call
 * `onrp_node_start()` afterwards for a device that has joined its
 * network, `onrp_node_join()` for one that has not
 * (`onrp_node_join_info()` tells which).
 *
 * The node reads from flash what it kept: its identity, the network's
 * keys, its Long RD ID. From now on the hooks run on the node's own
 * thread (`CONFIG_ONRP_NODE_THREAD_STACK_SIZE`, `…_PRIORITY`). One node
 * per device.
 *
 * @param node The node: an object the app defines, `static`, and gives to
 *             every other function. Its content is the node's.
 * @param config The node's configuration: the role and the hooks.
 *             Copied, except what `endpoints` and `hooks` point to.
 * @return 0 when set up, else a negative errno. Any other than the ones
 *         below is the radio's, for example when the modem does not
 *         run the DECT NR+ firmware.
 * @retval -EALREADY  A node is set up already.
 * @retval -ENOTSUP   A role the build has no memory for: `may_route`
 *                    without `CONFIG_ONRP_NODE_ROUTING`, the sink
 *                    without `CONFIG_ONRP_NODE_SINK`, a member in a
 *                    build with `CONFIG_ONRP_NODE_SINK` alone.
 * @retval -EINVAL    `node` or `config` is NULL, more endpoints than
 *                    `ONRP_NODE_ENDPOINTS_MAX`, an endpoint with an odd
 *                    number, `endpoint_count` without `endpoints`, or
 *                    the sink without a `network_id`.
 */
int onrp_node_init(struct onrp_node *node, const struct onrp_node_cfg *config);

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
