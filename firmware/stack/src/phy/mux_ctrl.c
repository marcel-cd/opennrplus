// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One radio, two users (<onrp/phy/mux.h>): bring-up, the shared settings
 * and the operations table each user's port instance carries.
 */

#include <errno.h>
#include <string.h>

#include <onrp/phy/mux.h>

#include "mux_priv.h"

static struct onrp_phy_mux_user *user_of(const struct onrp_phy *phy)
{
	return phy->ctx;
}

static struct onrp_phy *radio_of(const struct onrp_phy *phy)
{
	return user_of(phy)->mux->radio;
}

static bool both_up(const struct onrp_phy_mux *m)
{
	return m->user[0].up && m->user[1].up;
}

static int init(struct onrp_phy *phy, const struct onrp_phy_cfg *cfg, onrp_phy_evt_cb_t cb,
		void *user)
{
	struct onrp_phy_mux_user *us = user_of(phy);
	struct onrp_phy_mux *m = us->mux;

	if (us->up) {
		return -EALREADY;
	}
	/* The first user brings the radio up, with its configuration; the
	 * second shares it as it is. One its environment brought up already
	 * hands its events to onrp_phy_mux_radio_evt(). */
	if (!m->radio_up) {
		int err = onrp_phy_init(m->radio, cfg, mux_evt, m);

		if (err && err != -EALREADY) {
			return err;
		}
		m->radio_up = true;
	}
	phy->cb = cb;
	phy->user = user;
	us->up = true;
	return 0;
}

static int power_set(struct onrp_phy *phy, enum onrp_phy_power p)
{
	return onrp_phy_power_set(radio_of(phy), p);
}

static enum onrp_phy_power power(const struct onrp_phy *phy)
{
	return onrp_phy_power(radio_of(phy));
}

/* With both users attached the radio keeps its profile: changing it
 * needs an idle radio, and the other user's operations are on it. */
static int profile_set(struct onrp_phy *phy, enum onrp_phy_profile p)
{
	return both_up(user_of(phy)->mux) ? 0 : onrp_phy_profile_set(radio_of(phy), p);
}

static enum onrp_phy_profile profile(const struct onrp_phy *phy)
{
	return onrp_phy_profile(radio_of(phy));
}

static int time_get(struct onrp_phy *phy, uint64_t *now)
{
	return onrp_phy_time_get(radio_of(phy), now);
}

static uint16_t short_id(const struct onrp_phy *phy)
{
	return onrp_phy_short_id(radio_of(phy));
}

/* TS 103 636-4 4.2.3.3: one Short RD ID per RD; the PT's (user 0). */
static int short_id_set(struct onrp_phy *phy, uint16_t id)
{
	return user_of(phy)->ix == 0 ? onrp_phy_short_id_set(radio_of(phy), id) : 0;
}

static uint32_t network_id(const struct onrp_phy *phy)
{
	return onrp_phy_network_id(radio_of(phy));
}

static int network_id_set(struct onrp_phy *phy, uint32_t id)
{
	return onrp_phy_network_id_set(radio_of(phy), id);
}

static uint16_t carrier(const struct onrp_phy *phy)
{
	return onrp_phy_carrier(radio_of(phy));
}

static int carrier_set(struct onrp_phy *phy, uint16_t c)
{
	return onrp_phy_carrier_set(radio_of(phy), c);
}

static const struct onrp_phy_caps *caps(const struct onrp_phy *phy)
{
	return onrp_phy_caps(radio_of(phy));
}

/* The radio's responder is the multiplexer's while any user has one. */
static int harq_responder_set(struct onrp_phy *phy, onrp_phy_harq_responder_t fn, void *user)
{
	struct onrp_phy_mux_user *us = user_of(phy);
	struct onrp_phy_mux *m = us->mux;

	us->harq_fn = fn;
	us->harq_user = user;
	if (m->user[0].harq_fn != NULL || m->user[1].harq_fn != NULL) {
		return onrp_phy_harq_responder_set(m->radio, mux_harq, m);
	}
	return onrp_phy_harq_responder_set(m->radio, NULL, NULL);
}

static int harq_timing_set(struct onrp_phy *phy, uint64_t grid, uint8_t delay)
{
	return onrp_phy_harq_timing_set(radio_of(phy), grid, delay);
}

static uint8_t harq_delay(const struct onrp_phy *phy)
{
	return onrp_phy_harq_delay(radio_of(phy));
}

static uint32_t dropped_events(const struct onrp_phy *phy)
{
	return onrp_phy_dropped_events(radio_of(phy));
}

static const struct onrp_phy_ops mux_ops = {
	.init = init,
	.power_set = power_set,
	.power = power,
	.profile_set = profile_set,
	.profile = profile,
	.time_get = time_get,
	.tx = mux_tx,
	.rx = mux_rx,
	.rssi = mux_rssi,
	.cancel = mux_cancel,
	.short_id = short_id,
	.short_id_set = short_id_set,
	.network_id = network_id,
	.network_id_set = network_id_set,
	.carrier = carrier,
	.carrier_set = carrier_set,
	.caps = caps,
	.harq_responder_set = harq_responder_set,
	.harq_timing_set = harq_timing_set,
	.harq_delay = harq_delay,
	.dropped_events = dropped_events,
};

void onrp_phy_mux_init(struct onrp_phy_mux *m, struct onrp_phy *radio)
{
	memset(m, 0, sizeof(*m));
	m->radio = radio;
	for (unsigned int i = 0; i < ONRP_PHY_MUX_USERS; i++) {
		struct onrp_phy_mux_user *us = &m->user[i];

		us->mux = m;
		us->ix = (uint8_t)i;
		us->phy = (struct onrp_phy){.ops = &mux_ops, .ctx = us};
	}
}

struct onrp_phy *onrp_phy_mux_user(struct onrp_phy_mux *m, unsigned int ix)
{
	return ix < ONRP_PHY_MUX_USERS ? &m->user[ix].phy : NULL;
}

void onrp_phy_mux_lock_set(struct onrp_phy_mux *m, onrp_phy_mux_lock_t lock,
			   onrp_phy_mux_unlock_t unlock)
{
	m->lock = lock;
	m->unlock = unlock;
}

void onrp_phy_mux_radio_evt(struct onrp_phy *radio, const struct onrp_phy_evt *evt, void *mux)
{
	mux_evt(radio, evt, mux);
}
