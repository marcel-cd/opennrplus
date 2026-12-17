// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A developer's node app in the simulator (doc/simulator/engine.org, "Your
 * own app"): the app's own source, built for the PC as a shared library
 * with the part of Zephyr's API in include/zephyr/. The engine loads one
 * copy of it per node — its variables are that node's — and gives each
 * copy its host. Between the two, nothing else.
 */

#ifndef SIM_APP_H_
#define SIM_APP_H_

#include <stdint.h>

#define ONRP_SIM_APP_VERSION 1U

struct onrp_node;
struct onrp_node_cfg;
struct onrp_node_join_info;

/* What the engine gives a copy: its node in the simulated network. */
struct onrp_sim_app_host {
	void *ctx;
	/* The simulator's clock, ms. */
	uint64_t (*now_ms)(void *ctx);
	/* run() at this time (a wake-up asked twice comes twice). */
	void (*wake_at)(void *ctx, uint64_t ms);
	/* A line of the app's log: level 1 error … 4 debug. */
	void (*log)(void *ctx, int level, const char *module, const char *text);
	/* An output pin changed (its devicetree name: led0, ...). */
	void (*gpio)(void *ctx, const char *pin, int value);
	/* onrp_node_init(): the node on the device's simulated radio. */
	int (*node_init)(void *ctx, struct onrp_node *n, const struct onrp_node_cfg *cfg);
	/* What onrp_node_join_info() says: every node has joined already. */
	void (*join_info)(void *ctx, struct onrp_node_join_info *ji);
};

/* What a copy gives the engine: the symbol `onrp_sim_app`. */
struct onrp_sim_app {
	uint32_t version; /* ONRP_SIM_APP_VERSION */
	void (*attach)(const struct onrp_sim_app_host *host);
	/* Switched on: the app's main(). */
	int (*main)(void);
	/* Its work due by now (the engine's wake-up). */
	void (*run)(uint64_t now_ms);
	/* Switched off: its work dropped. */
	void (*off)(void);
	/* An input pin set from the scenario: its callbacks run. -ENOENT a
	 * pin the app did not name. */
	int (*input)(const char *pin, int value);
};

#endif /* SIM_APP_H_ */
