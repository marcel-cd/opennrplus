// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: the contract every backend implements — an
 * operations table and the instance that carries it. Users call the
 * wrappers in <onrp/phy/api.h>; backends fill in a struct onrp_phy_ops
 * and hand out instances (nrf91: onrp_phy_nrf91(); sim: one per node).
 * Part of <onrp/phy.h>; include that.
 *
 * Rules for a backend:
 *  - Times are stack ticks (<onrp/phy/types.h>); the backend converts.
 *  - Results are enum onrp_phy_result; the backend maps its own codes.
 *  - Every accepted operation ends in exactly one OP_DONE.
 *  - Events go to phy->cb(phy, evt, phy->user), set by ops->init; never
 *    from inside an ops call of the same instance (no re-entrance).
 *  - Getters (short_id, network_id, carrier, caps, harq_delay, profile,
 *    power) do not block and are safe in the HARQ responder.
 */

#ifndef ONRP_PHY_PORT_H_
#define ONRP_PHY_PORT_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/phy/caps.h>
#include <onrp/phy/config.h>
#include <onrp/phy/events.h>
#include <onrp/phy/harq.h>
#include <onrp/phy/ops.h>
#include <onrp/phy/power.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_phy_ops {
	/* Bring the radio up and ON in cfg->profile; store cb and user in
	 * phy. Blocking. -EALREADY if already initialised. */
	int (*init)(struct onrp_phy *phy, const struct onrp_phy_cfg *cfg, onrp_phy_evt_cb_t cb,
		    void *user);
	/* Step to a power state (<onrp/phy/power.h>). Blocking. */
	int (*power_set)(struct onrp_phy *phy, enum onrp_phy_power p);
	enum onrp_phy_power (*power)(const struct onrp_phy *phy);
	/* Switch the power profile. Blocking; no operation may be pending. */
	int (*profile_set)(struct onrp_phy *phy, enum onrp_phy_profile p);
	enum onrp_phy_profile (*profile)(const struct onrp_phy *phy);
	/* Current stack time. May block (nrf91 asks the modem). */
	int (*time_get)(struct onrp_phy *phy, uint64_t *now);
	/* Schedule; 0 = accepted, the outcome arrives as OP_DONE. */
	int (*tx)(struct onrp_phy *phy, const struct onrp_phy_tx *tx);
	int (*rx)(struct onrp_phy *phy, const struct onrp_phy_rx *rx);
	int (*rssi)(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi);
	/* Cancel an operation or ONRP_PHY_HANDLE_ALL; each still ends in
	 * OP_DONE. */
	int (*cancel)(struct onrp_phy *phy, uint32_t handle);
	uint16_t (*short_id)(const struct onrp_phy *phy);
	int (*short_id_set)(struct onrp_phy *phy, uint16_t id);
	uint32_t (*network_id)(const struct onrp_phy *phy);
	/* Takes effect for operations scheduled afterwards. */
	int (*network_id_set)(struct onrp_phy *phy, uint32_t id);
	uint16_t (*carrier)(const struct onrp_phy *phy);
	int (*carrier_set)(struct onrp_phy *phy, uint16_t carrier);
	/* Read at init (and every power-up from OFF). Never NULL. */
	const struct onrp_phy_caps *(*caps)(const struct onrp_phy *phy);
	/* Stored by the backend; the update must be safe against a
	 * responder call running at the same time. */
	int (*harq_responder_set)(struct onrp_phy *phy, onrp_phy_harq_responder_t fn,
				  void *user);
	int (*harq_timing_set)(struct onrp_phy *phy, uint64_t grid, uint8_t delay);
	uint8_t (*harq_delay)(const struct onrp_phy *phy);
	/* Events the backend had to drop (queue full); 0 if it can't. */
	uint32_t (*dropped_events)(const struct onrp_phy *phy);
};

/* One radio. */
struct onrp_phy {
	const struct onrp_phy_ops *ops;
	void *ctx;              /* backend state */
	onrp_phy_evt_cb_t cb;   /* set by ops->init */
	void *user;             /* passed to cb */
};

/* For backends: hand an event to the instance's callback. */
static inline void onrp_phy_deliver(struct onrp_phy *phy, const struct onrp_phy_evt *evt)
{
	if (phy->cb != NULL) {
		phy->cb(phy, evt, phy->user);
	}
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_PORT_H_ */
