// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * HARQ fast path (TS 103 636-4 5.5): a PCC that asks us for HARQ
 * feedback goes to the MAC's responder right there in the modem
 * interrupt, and the response is scheduled with
 * nrf_modem_dect_phy_tx_harq() before the handler returns. Contract in
 * onrp/phy/harq.h.
 */

#include <zephyr/kernel.h>
#include <zephyr/spinlock.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

/* HARQ response timing in one word, so the ISR reads grid and D
 * consistently: bits 0-15 grid phase in ticks (< one subslot), bits
 * 16-23 D, bit 24 = grid set. */
#define HT_GRID_SET               BIT(24)
#define HT_WORD(set, phase, d)    ((atomic_val_t)(((set) ? HT_GRID_SET : 0U) | \
						  ((uint32_t)(d) << 16) | (phase)))
#define HT_PHASE(w)               ((uint32_t)(w) & 0xFFFFU)
#define HT_DELAY(w)               ((uint8_t)(((uint32_t)(w) >> 16) & 0xFFU))

static atomic_t harq_timing = ATOMIC_INIT(HT_WORD(false, 0U, ONRP_PHY_HARQ_DELAY_DEFAULT));
/* Writers of harq_timing / harq_timing_set; responder + user pair. */
static struct k_spinlock harq_lock;
/* onrp_phy_harq_timing_set() was called. */
static bool harq_timing_set;

/* Read in the modem ISR under harq_lock, so it never sees a responder
 * with the other one's user pointer. */
static onrp_phy_harq_responder_t harq_fn;
static void *harq_user;

/* Runs before the payload has been decoded; see onrp/phy/harq.h for
 * the responder contract. */
void nrf91_harq_respond(const struct nrf_modem_dect_phy_pcc_event *p,
			const struct onrp_phy_plcf *h, uint64_t time)
{
	k_spinlock_key_t key = k_spin_lock(&harq_lock);
	onrp_phy_harq_responder_t fn = harq_fn;
	void *user = harq_user;

	k_spin_unlock(&harq_lock, key);

	/* 5.5.2: feedback only for type 2 format 000 with our Short
	 * Network ID and our Short RD ID as receiver; everything else gets
	 * none. */
	if (fn == NULL || h->type != ONRP_PHY_PLCF_TYPE_2 || h->format != ONRP_PHY_FMT_HARQ ||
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

	if (!fn(&nrf91_inst, &req, &resp, user)) {
		return;
	}

	/* What tx_harq needs (nrf_modem_dect_phy.h): addressed to the
	 * sender, feedback format 1 (Table 6.2.2-2a) for its process,
	 * generated as NACK — the modem sets ACK once the payload CRC
	 * passes. The responder only chooses Buffer Status and CQI. */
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
		nrf91_evt_harq_not_sent(resp.handle, time);
	}
}

void nrf91_harq_delay_from_caps(void)
{
	/* caps->harq_delay: the modem's feedback delay, or the default if
	 * it reported none or one out of range (nrf91_caps.c). */
	uint8_t d = nrf91_op_caps(&nrf91_inst)->harq_delay;

	k_spinlock_key_t key = k_spin_lock(&harq_lock);

	if (!harq_timing_set) {
		atomic_set(&harq_timing, HT_WORD(false, 0U, d));
	}
	k_spin_unlock(&harq_lock, key);
}

/* ---- Operations ------------------------------------------------------------- */

int nrf91_op_harq_responder_set(struct onrp_phy *inst, onrp_phy_harq_responder_t fn, void *user)
{
	ARG_UNUSED(inst);

	k_spinlock_key_t key = k_spin_lock(&harq_lock);

	harq_fn = fn;
	harq_user = user;
	k_spin_unlock(&harq_lock, key);
	return 0;
}

int nrf91_op_harq_timing_set(struct onrp_phy *inst, uint64_t grid, uint8_t delay)
{
	ARG_UNUSED(inst);
	if (delay > ONRP_PHY_HARQ_DELAY_MAX) {
		return -EINVAL;
	}

	k_spinlock_key_t key = k_spin_lock(&harq_lock);

	harq_timing_set = true;
	atomic_set(&harq_timing, HT_WORD(true, (uint32_t)(grid % ONRP_PHY_SUBSLOT_TICKS), delay));
	k_spin_unlock(&harq_lock, key);
	return 0;
}

uint8_t nrf91_op_harq_delay(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return HT_DELAY(atomic_get(&harq_timing));
}
