// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * radio_gap — the bench experiment for the frame map's guard
 * (doc/stack/mac.org, the bench test of the frame-map guard): how soon
 * after the end of a TX the modem runs the next RX. The FT turns from one block's DL TX to the
 * next block's UL RX; the frame map keeps G = ⌈reported gap / subslot⌉
 * = 2 subslots for that, a quarter of every block.
 *
 * One measurement: a TX of 2 subslots (PLCF type 2 format 001,
 * broadcast, MCS1, 0 dBm) at T, then a single-shot RX of one subslot
 * from T + 2 subslots + gap; both OP_DONE results. The radio runs the
 * FT's profile (immediate) for it. Only while ping-pong and the MAC are
 * idle; their events are ignored by them, ours by the handle kind.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <onrp/phy.h>

#include <onrp/phy/nrf91.h>
#include "radio_gap.h"

#define KIND        0xFU /* handle kind no other module uses */
#define HANDLE(seq) ((KIND << 28) | ((seq) & 0x0FFFFFFFU))
#define S           ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static K_SEM_DEFINE(done, 0, 1);
static atomic_t active;
static uint32_t seq;
static uint8_t tx_res, rx_res;
static bool tx_done, rx_done;
static uint8_t payload[37]; /* the TBS of 2 subslots at MCS1 */

/* The PHY event thread. */
void radio_gap_on_phy_evt(const struct onrp_phy_evt *evt)
{
	if (!atomic_get(&active) || evt->type != ONRP_PHY_EVT_OP_DONE ||
	    (evt->handle >> 28) != KIND || ((evt->handle & 0x0FFFFFFFU) >> 1) != (seq & 0x7FFFFFFU)) {
		return;
	}
	if (evt->handle & 1U) {
		rx_res = evt->result;
		rx_done = true;
	} else {
		tx_res = evt->result;
		tx_done = true;
	}
	if (tx_done && rx_done) {
		k_sem_give(&done);
	}
}

int radio_gap_measure(uint32_t gap, uint8_t *tx_result, uint8_t *rx_result)
{
	struct onrp_phy *phy = onrp_phy_nrf91();
	enum onrp_phy_profile old = onrp_phy_profile(phy);
	uint64_t now;
	int err = 0;

	if (old != ONRP_PHY_PROFILE_IMMEDIATE) {
		err = onrp_phy_profile_set(phy, ONRP_PHY_PROFILE_IMMEDIATE);
	}
	if (err == 0) {
		err = onrp_phy_time_get(phy, &now);
	}
	if (err) {
		return err;
	}

	uint64_t t = now + ONRP_PHY_MS_TO_TICKS(20); /* far beyond any lead */

	seq++;
	tx_done = rx_done = false;
	k_sem_reset(&done);
	atomic_set(&active, 1);

	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = HANDLE(seq << 1),
		.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST,
		.mcs = 1,
		.tx_power = onrp_phy_tx_power_code(0),
		.data = payload,
		.len = sizeof(payload),
	};
	const struct onrp_phy_rx rx = {
		.start_time = t + 2U * S + gap,
		.handle = HANDLE((seq << 1) | 1U),
		.duration = (uint32_t)S,
		.mode = ONRP_PHY_RX_SINGLE_SHOT,
		.receiver_filter = onrp_phy_short_id(phy), /* nothing to lock on */
	};

	err = onrp_phy_tx(phy, &tx);
	if (err == 0) {
		err = onrp_phy_rx(phy, &rx);
		if (err) {
			(void)onrp_phy_cancel(phy, tx.handle);
		}
	}
	if (err == 0 && k_sem_take(&done, K_MSEC(500)) != 0) {
		(void)onrp_phy_cancel(phy, ONRP_PHY_HANDLE_ALL);
		err = -ETIMEDOUT;
	}
	atomic_set(&active, 0);
	*tx_result = tx_res;
	*rx_result = rx_res;
	if (old != ONRP_PHY_PROFILE_IMMEDIATE) {
		(void)onrp_phy_profile_set(phy, old);
	}
	return err;
}
