// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: what users call. Every call takes the instance and
 * forwards to its backend (<onrp/phy/port.h>); nothing here touches a
 * radio itself. Part of <onrp/phy.h>; include that.
 */

#ifndef ONRP_PHY_API_H_
#define ONRP_PHY_API_H_

#include <stdint.h>

#include <onrp/phy/port.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Bring-up, power ------------------------------------------------------ */

/* Bring the radio up and ON in cfg->profile. Blocking; call once from a
 * thread. cb receives every RX / RX_ERR / OP_DONE / RSSI event with
 * `user`. */
static inline int onrp_phy_init(struct onrp_phy *phy, const struct onrp_phy_cfg *cfg,
				onrp_phy_evt_cb_t cb, void *user)
{
	return phy->ops->init(phy, cfg, cb, user);
}

/* Step to `p` through the states in between. Blocking. Going down
 * cancels every operation (each still reports OP_DONE). Coming back
 * from OFF re-initialises the radio and keeps the profile, carrier,
 * short ID, HARQ responder and timing. */
static inline int onrp_phy_power_set(struct onrp_phy *phy, enum onrp_phy_power p)
{
	return phy->ops->power_set(phy, p);
}

static inline enum onrp_phy_power onrp_phy_power(const struct onrp_phy *phy)
{
	return phy->ops->power(phy);
}

/* Switch the power profile now. Blocking. No operations may be
 * scheduled. With the radio off it takes effect at the next power-up. */
static inline int onrp_phy_profile_set(struct onrp_phy *phy, enum onrp_phy_profile p)
{
	return phy->ops->profile_set(phy, p);
}

static inline enum onrp_phy_profile onrp_phy_profile(const struct onrp_phy *phy)
{
	return phy->ops->profile(phy);
}

/* ---- Operations ----------------------------------------------------------- */

/* Current stack time. May block. */
static inline int onrp_phy_time_get(struct onrp_phy *phy, uint64_t *now)
{
	return phy->ops->time_get(phy, now);
}

/* Schedule an operation (<onrp/phy/ops.h>). 0 if the backend accepted
 * it; the outcome arrives as ONRP_PHY_EVT_OP_DONE with the same handle. */
static inline int onrp_phy_tx(struct onrp_phy *phy, const struct onrp_phy_tx *tx)
{
	return phy->ops->tx(phy, tx);
}

static inline int onrp_phy_rx(struct onrp_phy *phy, const struct onrp_phy_rx *rx)
{
	return phy->ops->rx(phy, rx);
}

static inline int onrp_phy_rssi(struct onrp_phy *phy, const struct onrp_phy_rssi *rssi)
{
	return phy->ops->rssi(phy, rssi);
}

/* Cancel a scheduled or running operation (or ONRP_PHY_HANDLE_ALL).
 * The cancelled operation still reports OP_DONE. */
static inline int onrp_phy_cancel(struct onrp_phy *phy, uint32_t handle)
{
	return phy->ops->cancel(phy, handle);
}

/* ---- Identities, carrier -------------------------------------------------- */

/* This device's Short RD ID (never 0 or 0xFFFF). Starts as a value
 * chosen by the backend; the MAC sets its random one (TS 103 636-4
 * 4.2.3.3). */
static inline uint16_t onrp_phy_short_id(const struct onrp_phy *phy)
{
	return phy->ops->short_id(phy);
}

static inline int onrp_phy_short_id_set(struct onrp_phy *phy, uint16_t id)
{
	return phy->ops->short_id_set(phy, id);
}

static inline uint32_t onrp_phy_network_id(const struct onrp_phy *phy)
{
	return phy->ops->network_id(phy);
}

/* Change the Network ID (TS 103 636-4 4.2.3.1: neither the 24 MSB nor
 * the 8 LSB may be zero, else -EINVAL) for the operations scheduled
 * after the call — e.g. when the network configuration arrives (C1). */
static inline int onrp_phy_network_id_set(struct onrp_phy *phy, uint32_t id)
{
	return phy->ops->network_id_set(phy, id);
}

static inline uint16_t onrp_phy_carrier(const struct onrp_phy *phy)
{
	return phy->ops->carrier(phy);
}

/* Change the default carrier. Only within the configured band group. */
static inline int onrp_phy_carrier_set(struct onrp_phy *phy, uint16_t carrier)
{
	return phy->ops->carrier_set(phy, carrier);
}

/* ---- Capabilities, HARQ --------------------------------------------------- */

/* Read at init (valid == false if the radio didn't answer). */
static inline const struct onrp_phy_caps *onrp_phy_caps(const struct onrp_phy *phy)
{
	return phy->ops->caps(phy);
}

/* Register the HARQ fast-path responder (<onrp/phy/harq.h>); NULL = no
 * responses. */
static inline int onrp_phy_harq_responder_set(struct onrp_phy *phy,
					      onrp_phy_harq_responder_t fn, void *user)
{
	return phy->ops->harq_responder_set(phy, fn, user);
}

/* HARQ response timing (TS 103 636-4 5.5.1).
 * grid: any stack time on a subslot boundary of this device's subslot
 *   grid (an FT: its frame start; a PT: its FT's frame start), so n is
 *   counted in the receiver's grid as 5.5.1 requires.
 * delay: D in subslots, 0..ONRP_PHY_HARQ_DELAY_MAX — the value this RD
 *   signals as its HARQ feedback delay (6.4.3.5).
 * Until called: no grid (the received STF counts as a subslot
 * boundary) and D = caps->harq_delay. */
static inline int onrp_phy_harq_timing_set(struct onrp_phy *phy, uint64_t grid, uint8_t delay)
{
	return phy->ops->harq_timing_set(phy, grid, delay);
}

/* D in use. */
static inline uint8_t onrp_phy_harq_delay(const struct onrp_phy *phy)
{
	return phy->ops->harq_delay(phy);
}

/* Events dropped because the backend's queue was full. */
static inline uint32_t onrp_phy_dropped_events(const struct onrp_phy *phy)
{
	return phy->ops->dropped_events(phy);
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_API_H_ */
