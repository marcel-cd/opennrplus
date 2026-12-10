// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A node (<onrp/node.h>, plan 4.5n) on a simulated device: the
 * simulator's environment for it. Every MAC instance the node sets up goes
 * onto the device's radio (onrp_sim_mac_attach_phy()), its indications to
 * onrp_node_mac_ind(); hooks run at once, in the simulator's time.
 */

#ifndef ONRP_SIM_NODE_ENV_H_
#define ONRP_SIM_NODE_ENV_H_

#include <onrp/node.h>
#include <onrp/sim.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the simulated device adds to the node's configuration. */
struct onrp_sim_node_env_cfg {
	struct onrp_mac_fixed fixed; /* the network's fixed settings (4.10) */
	struct onrp_phy_cfg phy;     /* network ID, carrier, profile */
	/* Trees set by hand (plan 4.5a): with `channels`, radio.channel of
	 * the PT / a sink's FT [0] and of a member's FT [1] instead of the
	 * node's (0: search / scan). Given when an instance is attached; one
	 * the node sets up anew (a pledge's start, a new identity or role)
	 * takes the node's own channel. */
	bool channels;
	uint16_t channel[2];
	/* The node's hooks from a queue, as on Zephyr (an app's, whose hooks
	 * may call the node): every event to post(post_ctx, e), which runs
	 * it later with onrp_node_evt_run() — a message's octets copied, as
	 * <onrp/node_env.h> says. NULL: at once. */
	void (*post)(void *ctx, const struct onrp_node_evt *e);
	void *post_ctx;
};

/* onrp_node_init_env() on the simulator's node `node` (its device); one per node. */
int onrp_sim_node_env(struct onrp_sim *w, int node, struct onrp_node *n,
		       const struct onrp_node_cfg *cfg, const struct onrp_sim_node_env_cfg *sc);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_SIM_NODE_ENV_H_ */
