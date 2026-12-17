// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The developer's app on a node, between eng_app.c and eng_app_hooks.c
 * (not an interface). */

#ifndef ENG_APP_H_
#define ENG_APP_H_

#include <sim_app.h>

#include "eng_priv.h"

#define APP_QUEUE 16 /* hooks waiting for the app's wake-up */

struct app_node {
	void *lib;                     /* its copy of the library */
	const struct onrp_sim_app *a;
	struct onrp_sim_app_host host;
	struct onrp_mac_cfg settings;  /* the network's when it was added */
	const struct onrp_node_hooks *hooks; /* the app's */
	void *user;
	struct onrp_node_hooks chain;  /* the engine's, then the app's */
	struct onrp_node_evt q[APP_QUEUE];
	uint8_t buf[APP_QUEUE][ONRP_NET_SDU_MAX]; /* their messages' octets */
	uint8_t head, n;
	uint32_t dropped;              /* hooks the queue had no room for */
};

extern struct app_node app_nodes[ENG_NODES];

/* eng_app_hooks.c: the chain for the app's hooks (NULL where neither has one). */
void app_chain(struct app_node *an, const struct onrp_node_hooks *app, void *user);

#endif /* ENG_APP_H_ */
