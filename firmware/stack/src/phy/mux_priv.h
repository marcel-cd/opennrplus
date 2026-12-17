// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The multiplexer's internals, shared by mux.c and mux_ctrl.c. */

#ifndef ONRP_PHY_MUX_PRIV_H_
#define ONRP_PHY_MUX_PRIV_H_

#include <onrp/phy/mux.h>

/* The table's lock (onrp_phy_mux_lock_set()); none: 0. */
static inline unsigned int mux_lock(struct onrp_phy_mux *m)
{
	return m->lock != NULL ? m->lock() : 0U;
}

static inline void mux_unlock(struct onrp_phy_mux *m, unsigned int key)
{
	if (m->unlock != NULL) {
		m->unlock(key);
	}
}

struct onrp_phy_mux_op *mux_op_by_id(struct onrp_phy_mux *m, uint32_t id);
struct onrp_phy_mux_op *mux_op_new(struct onrp_phy_mux *m, uint8_t u, uint32_t handle);

int mux_tx(struct onrp_phy *phy, const struct onrp_phy_tx *tx);
int mux_rx(struct onrp_phy *phy, const struct onrp_phy_rx *rx);
int mux_rssi(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi);
int mux_cancel(struct onrp_phy *phy, uint32_t handle);

void mux_evt(struct onrp_phy *radio, const struct onrp_phy_evt *evt, void *arg);
bool mux_harq(struct onrp_phy *radio, const struct onrp_phy_harq_req *req,
	      struct onrp_phy_tx *resp, void *arg);

#endif /* ONRP_PHY_MUX_PRIV_H_ */
