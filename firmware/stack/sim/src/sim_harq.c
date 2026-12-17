// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The HARQ fast path in the sim backend (TS 103 636-4 5.5; contract in
 * onrp/phy/harq.h): the responder runs when the header is judged, the
 * response is scheduled at subslot n + D + 1 and says ACK only if the
 * payload passes — as the nrf91 modem does.
 */

#include <string.h>

#include <onrp/util.h>

#include "sim_priv.h"

void sim_harq_respond(struct sim_node *r, const struct sim_tx *t, const struct onrp_phy_plcf *h,
		      const struct sim_quality *q)
{
	/* 5.5.2: feedback only for type 2 format 000 to our Short RD ID
	 * (the Short Network ID was checked by the filter). */
	if (r->harq_fn == NULL || h->type != ONRP_PHY_PLCF_TYPE_2 ||
	    h->format != ONRP_PHY_FMT_HARQ || h->receiver_id != r->short_id) {
		return;
	}

	/* In r's clock: its grid, its view of the STF. */
	uint64_t stf = sim_local(r, t->start);
	uint64_t grid = r->harq_grid_set ? r->harq_grid : stf;
	struct onrp_phy_harq_req req = {
		.handle = r->ops[r->lock.op].handle,
		.stf_time = stf,
		.plcf = *h,
		.rssi_2 = q->rssi_q1,
		.snr = q->snr_q2,
		/* 5.5.1: subslot n + D + 1, n = where the reception ends. */
		.resp_time = onrp_phy_harq_resp_time(stf, h->subslots, grid, r->harq_delay),
	};
	struct onrp_phy_tx resp = {
		.receiver_id = h->transmitter_id,
		.fb = {.format = ONRP_PHY_FB_FORMAT_1,
		       .info = onrp_phy_fb1_info(h->harq.process, false, 0, 0)},
	};

	if (!r->harq_fn(&r->phy, &req, &resp, r->harq_user)) {
		return;
	}

	/* As the nrf91 backend: to the sender, format 1 for its process,
	 * NACK until the payload passes, no LBT. */
	resp.receiver_id = h->transmitter_id;
	resp.lbt_period = 0;
	resp.fb.format = ONRP_PHY_FB_FORMAT_1;
	resp.fb.info = onrp_phy_fb1_info(h->harq.process, false, ONRP_PHY_FB1_BS(resp.fb.info),
					  ONRP_PHY_FB1_CQI(resp.fb.info));
	if (resp.start_time == 0) {
		resp.start_time = req.resp_time;
	}

	struct onrp_phy_plcf rh;
	int ix = -1;

	if (resp.hdr != ONRP_PHY_HDR_T1 &&
	    onrp_phy_tx_plcf(&resp, r->network_id, r->short_id, &rh) == 0) {
		ix = sim_op_alloc(r);
	}
	if (ix < 0) {
		sim_op_report(r, resp.handle, ONRP_PHY_ERR_NOT_SENT);
		return;
	}

	struct sim_op *o = &r->ops[ix];

	memset(o, 0, offsetof(struct sim_op, tx.data));
	o->kind = SIM_OP_TX;
	o->handle = resp.handle;
	o->carrier = resp.carrier != 0 ? resp.carrier : r->carrier;
	o->lstart = resp.start_time;
	o->lend = resp.start_time + (uint64_t)rh.subslots * ONRP_PHY_SUBSLOT_TICKS;
	o->start = sim_world(r, o->lstart);
	o->end = sim_world(r, o->lend);
	o->tx.plcf = rh;
	o->tx.harq_for = t->id;
	o->tx.len = (uint16_t)ONRP_MIN((size_t)resp.len, sizeof(o->tx.data));
	memcpy(o->tx.data, resp.data, o->tx.len);
	if (o->lstart < sim_now_local(r) + sim_lead(r, ONRP_PHY_OP_TX)) {
		sim_op_finish(r, ix, ONRP_PHY_ERR_LATE);
		return;
	}
	/* No conflict check: the RX op that got the packet ends with it
	 * (single-shot / semi-continuous). */
	sim_op_queue(r, ix);
}

/* The payload of the reception t passed: its HARQ response says ACK. */
void sim_harq_ack(struct sim_node *r, uint32_t tx_id)
{
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		struct sim_op *o = &r->ops[i];

		if (o->kind == SIM_OP_TX && !o->active && o->tx.harq_for == tx_id) {
			o->tx.plcf.fb.info |= 1U << 8; /* Table 6.2.2-2a: ACK */
		}
	}
}
