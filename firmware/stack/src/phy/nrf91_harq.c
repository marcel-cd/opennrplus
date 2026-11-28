// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * HARQ fast path (TS 103 636-4 5.5): a PCC that asks us for HARQ
 * feedback goes to the MAC's hook right there in the modem interrupt,
 * and the response is scheduled with nrf_modem_dect_phy_tx_harq()
 * before the handler returns. Contract in onrp/phy/harq.h.
 */

#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

/* HARQ processing time without a signalled HARQ feedback delay: 2
 * subslots, feedback at n + 3 (TS 103 636-4 5.5.1). The RD Capability
 * IE's field allows 0..6 (6.4.3.5). */
#define HARQ_DELAY_DEFAULT        2U
#define HARQ_DELAY_MAX            6U

/* HARQ response timing in one word, so the ISR reads grid and D
 * consistently: bits 0-15 grid phase in ticks (< one subslot), bits
 * 16-23 D, bit 24 = grid set. */
#define HT_GRID_SET               BIT(24)
#define HT_WORD(set, phase, d)    ((atomic_val_t)(((set) ? HT_GRID_SET : 0U) | \
						  ((uint32_t)(d) << 16) | (phase)))
#define HT_PHASE(w)               ((uint32_t)(w) & 0xFFFFU)
#define HT_DELAY(w)               ((uint8_t)(((uint32_t)(w) >> 16) & 0xFFU))

static atomic_t harq_timing = ATOMIC_INIT(HT_WORD(false, 0U, HARQ_DELAY_DEFAULT));
/* Writers of harq_timing / harq_timing_set. */
static struct k_spinlock harq_lock;
/* onrp_phy_harq_timing_set() was called. */
static bool harq_timing_set;

static onrp_phy_harq_hook_t harq_hook; /* read in the modem ISR */

/* Runs before the payload has been decoded; see onrp/phy/harq.h for
 * the hook contract. */
void nrf91_harq_respond(const struct nrf_modem_dect_phy_pcc_event *p,
			const struct onrp_phy_plcf *h, uint64_t time)
{
	onrp_phy_harq_hook_t hook = harq_hook;

	/* 5.5.2: feedback only for type 2 format 000 with our Short
	 * Network ID and our Short RD ID as receiver; everything else gets
	 * none. */
	if (hook == NULL || h->type != ONRP_PHY_PLCF_TYPE_2 || h->format != ONRP_PHY_FMT_HARQ ||
	    h->short_network_id != (nrf91_phy.network_id & 0xFF) ||
	    h->receiver_id != nrf91_phy.short_id) {
		return;
	}

	atomic_val_t w = atomic_get(&harq_timing);
	/* Without a grid the sender's STF counts as a subslot boundary. */
	uint64_t grid = (w & HT_GRID_SET) ? HT_PHASE(w) : p->stf_start_time;

	struct onrp_phy_harq_req req = {
		.handle = p->handle,
		.stf_time = p->stf_start_time,
		.plcf = *h,
		.rssi_2 = p->rssi_2,
		.snr = p->snr,
		/* 5.5.1: subslot n + D + 1, n = where the reception ended. */
		.resp_time = onrp_phy_harq_resp_time(p->stf_start_time, h->subslots, grid,
						      HT_DELAY(w)),
	};
	struct onrp_phy_tx resp = {
		.receiver_id = h->transmitter_id,
		.fb = {
			.format = ONRP_PHY_FB_FORMAT_1,
			.info = onrp_phy_fb1_info(h->harq.process, false, 0, 0),
		},
	};

	if (!hook(&req, &resp)) {
		return;
	}

	/* What tx_harq needs (nrf_modem_dect_phy.h): addressed to the
	 * sender, feedback format 1 (Table 6.2.2-2a) for its process,
	 * generated as NACK — the modem sets ACK once the payload CRC
	 * passes. The hook only chooses Buffer Status and CQI. */
	resp.receiver_id = h->transmitter_id;
	resp.lbt_period = 0;
	resp.fb.format = ONRP_PHY_FB_FORMAT_1;
	resp.fb.info = onrp_phy_fb1_info(h->harq.process, false, ONRP_PHY_FB1_BS(resp.fb.info),
					  ONRP_PHY_FB1_CQI(resp.fb.info));
	if (resp.start_time == 0) {
		resp.start_time = req.resp_time;
	}

	union nrf_modem_dect_phy_hdr hdr;
	struct nrf_modem_dect_phy_tx_params params;
	int err = resp.hdr == ONRP_PHY_HDR_T1 ? -EINVAL : nrf91_tx_prepare(&resp, &hdr, &params);

	if (err == 0) {
		/* Buffer Status and CQI for a feedback the modem writes
		 * itself (format 6 when its soft buffer runs out, result
		 * "ok-with-harq-reset"); the same nibbles as octet 9 of
		 * format 1 (impl. reading of the API, to verify). */
		params.bs_cqi = resp.fb.info & 0xFF;
		err = nrf_modem_dect_phy_tx_harq(&params);
	}
	if (err != 0) {
		nrf91_evt_harq_not_sent(resp.handle, time, err);
	}
}

void nrf91_harq_delay_from_caps(void)
{
	const struct onrp_phy_caps *c = onrp_phy_caps();
	uint8_t d = HARQ_DELAY_DEFAULT;

	if (c->valid && c->variant_count > 0 &&
	    c->variant[0].harq_feedback_delay <= HARQ_DELAY_MAX) {
		d = c->variant[0].harq_feedback_delay;
	}

	k_spinlock_key_t key = k_spin_lock(&harq_lock);

	if (!harq_timing_set) {
		atomic_set(&harq_timing, HT_WORD(false, 0U, d));
	}
	k_spin_unlock(&harq_lock, key);
}

/* ---- API --------------------------------------------------------------------- */

int onrp_phy_harq_hook_set(onrp_phy_harq_hook_t hook)
{
	/* One word: the ISR sees the old or the new hook, never half. */
	harq_hook = hook;
	return 0;
}

int onrp_phy_harq_timing_set(uint64_t grid, uint8_t delay)
{
	if (delay > HARQ_DELAY_MAX) {
		return -EINVAL;
	}

	k_spinlock_key_t key = k_spin_lock(&harq_lock);

	harq_timing_set = true;
	atomic_set(&harq_timing, HT_WORD(true, (uint32_t)(grid % ONRP_PHY_SUBSLOT_TICKS), delay));
	k_spin_unlock(&harq_lock, key);
	return 0;
}

uint8_t onrp_phy_harq_delay(void)
{
	return HT_DELAY(atomic_get(&harq_timing));
}
