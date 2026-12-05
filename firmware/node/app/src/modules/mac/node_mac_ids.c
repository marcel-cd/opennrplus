// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — see node_mac.h: the node's identity (the device's Long RD ID
 * until the join server gives one, the joined network's ID), and its
 * building blocks for the shell's views and bench switches.
 */

#include <errno.h>

#include <zephyr/kernel.h>

#include "identity.h"
#include "node_mac.h"

static bool assoc_on = true;

bool node_mac_assoc_on(void)
{
	return assoc_on;
}

/* ---- Identity ----------------------------------------------------------------------------- */

uint32_t node_mac_long_id(void)
{
	struct onrp_node_status st;

	return onrp_node_status(node_mac_node(), &st) == 0 ? st.long_id : 0;
}

int node_mac_long_id_set(uint32_t id)
{
	return onrp_node_identity_set(node_mac_node(), id != 0U ? id : identity_temp_long_id(), 0);
}

uint32_t node_mac_network_id(void)
{
	struct onrp_node_status st;

	return onrp_node_status(node_mac_node(), &st) == 0 ? st.network_id : 0;
}

int node_mac_network_id_set(uint32_t id)
{
	return onrp_node_identity_set(node_mac_node(), 0, id);
}

/* ---- The building blocks, for the shell ------------------------------------------------- */

struct onrp_mac *node_mac_lock(void)
{
	struct onrp_mac *m;

	onrp_node_lock(node_mac_node());
	m = onrp_node_pt(node_mac_node()) != NULL ? onrp_node_pt(node_mac_node()) : onrp_node_ft(node_mac_node());
	if (m == NULL || !m->running) {
		onrp_node_unlock(node_mac_node());
		return NULL;
	}
	return m;
}

void node_mac_unlock(void)
{
	onrp_node_unlock(node_mac_node());
}

int node_mac_child_get(unsigned int i, struct onrp_mac_child_info *c)
{
	int err = -EINVAL;

	onrp_node_lock(node_mac_node());
	if (onrp_node_ft(node_mac_node()) != NULL) {
		err = onrp_mac_child_get(onrp_node_ft(node_mac_node()), i, c);
	}
	onrp_node_unlock(node_mac_node());
	return err;
}

int node_mac_assoc_set(bool on)
{
	struct onrp_mac *pt;
	int err = 0;

	assoc_on = on;
	onrp_node_lock(node_mac_node());
	pt = onrp_node_pt(node_mac_node());
	if (pt != NULL && pt->running) {
		err = onrp_mac_pt_assoc_set(pt, on);
	}
	onrp_node_unlock(node_mac_node());
	return err;
}
