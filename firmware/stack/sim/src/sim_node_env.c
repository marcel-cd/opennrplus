// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator's environment for a node (<onrp/sim/node_env.h>, plan 4.5n):
 * each MAC instance the node sets up onto the device's radio, with the
 * device's fixed settings and radio profile; its indications to the node.
 */

#include <errno.h>

#include <onrp/sim/node_env.h>
#include <onrp/node_adv.h>

struct slot {
	struct onrp_node *n;
	struct onrp_mac *mac;
};

struct dev {
	struct onrp_sim *w;
	int ix;
	struct onrp_sim_node_env_cfg sc;
	struct slot slot[2];
};

static struct dev devs[ONRP_SIM_MAX_NODES];

static void indicate(struct onrp_sim *w, int node, const struct onrp_mac_ind *ind, void *user)
{
	const struct slot *s = user;

	(void)w;
	(void)node;
	onrp_node_mac_ind(s->n, s->mac, ind);
}

static int attach(void *ctx, int slot, struct onrp_mac *mac, struct onrp_phy *phy,
		  enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg)
{
	struct dev *d = ctx;
	struct onrp_mac_cfg c = *cfg;
	const struct onrp_sim_mac_cfg mc = {
		.role = role,
		.long_id = long_id,
		.mac_cfg = &c,
		.fixed = d->sc.fixed,
		.phy = d->sc.phy,
		.indicate = indicate,
		.user = &d->slot[slot],
	};

	if (slot < 0 || slot > 1) {
		return -EINVAL;
	}
	if (d->sc.channels) {
		c.radio.channel = d->sc.channel[slot];
	}
	d->slot[slot].mac = mac;
	return onrp_sim_mac_attach_phy(d->w, d->ix, slot, mac, phy, &mc);
}

static void post(void *ctx, const struct onrp_node_evt *e)
{
	const struct dev *d = ctx;

	d->sc.post(d->sc.post_ctx, e);
}

int onrp_sim_node_env(struct onrp_sim *w, int node, struct onrp_node *n,
		       const struct onrp_node_cfg *cfg, const struct onrp_sim_node_env_cfg *sc)
{
	struct dev *d;

	if (w == NULL || node < 0 || node >= ONRP_SIM_MAX_NODES || sc == NULL) {
		return -EINVAL;
	}
	d = &devs[node];
	*d = (struct dev){.w = w, .ix = node, .sc = *sc};
	d->slot[0].n = n;
	d->slot[1].n = n;

	const struct onrp_node_env env = {
		.radio = onrp_sim_phy(w, node),
		.attach = attach,
		.post = sc->post != NULL ? post : NULL,
		.ctx = d,
	};

	return onrp_node_init_env(n, cfg, &env);
}
