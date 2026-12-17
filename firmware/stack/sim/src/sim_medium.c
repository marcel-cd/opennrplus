// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The medium: the transmissions on air (and recently ended, for the
 * receptions and RSSI measurements that overlapped them). Putting one
 * on air offers it to every other radio.
 *
 * Like the nRF91 modem, a transmission carries its whole transport block
 * — the TBS of its MCS and packet length (TS 103 636-3 5.3) — with zeros
 * behind the payload it was given, and a receiver gets the whole block.
 */

#include <string.h>

#include <onrp/util.h>

#include "sim_priv.h"

/* A free slot, or the one that ended longest ago once it is past the
 * retention time; -1 if every slot is still needed. */
static int slot_alloc(struct onrp_sim *w)
{
	int best = -1;

	for (int i = 0; i < SIM_MAX_TX; i++) {
		const struct sim_tx *t = &w->tx[i];

		if (t->id == 0) {
			return i;
		}
		if (t->end + SIM_TX_RETAIN_TICKS <= w->now &&
		    (best < 0 || t->end < w->tx[best].end)) {
			best = i;
		}
	}
	return best;
}

int sim_medium_put(struct onrp_sim *w, struct sim_node *n, const struct sim_op *op)
{
	int s = slot_alloc(w);

	if (s < 0) {
		w->overflows++;
		sim_logf(w, n->ix, "medium full, transmission dropped");
		return -1;
	}

	struct sim_tx *t = &w->tx[s];
	int hlen;

	memset(t, 0, offsetof(struct sim_tx, data));
	hlen = onrp_phy_plcf_pack(&op->tx.plcf, t->plcf);
	if (hlen < 0) {
		return -1;
	}
	w->tx_id = w->tx_id + 1 != 0 ? w->tx_id + 1 : 1;
	t->id = w->tx_id;
	t->node = n->ix;
	t->carrier = op->carrier;
	t->start = op->start;
	t->end = op->end;
	t->power_q1 = (int16_t)(2 * onrp_phy_tx_power_dbm(op->tx.plcf.tx_power));
	t->plcf_type = op->tx.plcf.type;
	if (n->drop_payloads > 0) {
		n->drop_payloads--;
		t->corrupt = true;
	}

	int tbs = onrp_phy_tbs_bytes(op->tx.plcf.mcs, op->tx.plcf.subslots);
	size_t tb = tbs > (int)op->tx.len ? ONRP_MIN((size_t)tbs, sizeof(t->data)) : op->tx.len;

	memcpy(t->data, op->tx.data, op->tx.len);
	memset(t->data + op->tx.len, 0, tb - op->tx.len);
	t->len = (uint16_t)tb;

	/* Trace: who sent what, when, how loud. */
	uint64_t rec[6] = {
		t->node, t->start, t->end, t->carrier, (uint64_t)(int64_t)t->power_q1, t->len,
	};

	sim_trace(w, rec, sizeof(rec));
	sim_trace(w, t->plcf, (size_t)hlen);
	sim_trace(w, t->data, t->len);
	if (w->air != NULL) {
		const struct onrp_sim_air a = {
			.kind = ONRP_SIM_AIR_TX, .node = t->node, .peer = t->node,
			.plcf_type = t->plcf_type, .carrier = t->carrier, .len = t->len,
			.start = t->start, .end = t->end,
		};

		w->air(w->air_user, &a);
	}

	for (int r = 0; r < w->n_nodes; r++) {
		if (r != n->ix) {
			sim_rx_offer(w, &w->node[r], (uint16_t)s);
		}
	}
	return s;
}

void onrp_sim_payload_drop(struct onrp_sim *w, int node, uint8_t n)
{
	if (node >= 0 && node < w->n_nodes) {
		w->node[node].drop_payloads = n;
	}
}

void onrp_sim_unicast_block(struct onrp_sim *w, int tx, int rx, bool on)
{
	if (tx < 0 || tx >= w->n_nodes || rx < 0 || rx >= w->n_nodes) {
		return;
	}
	if (on) {
		w->node[rx].deaf_t2 |= 1ULL << tx;
	} else {
		w->node[rx].deaf_t2 &= ~(1ULL << tx);
	}
}

void onrp_sim_beacon_block(struct onrp_sim *w, int tx, int rx, bool on)
{
	if (tx < 0 || tx >= w->n_nodes || rx < 0 || rx >= w->n_nodes) {
		return;
	}
	if (on) {
		w->node[rx].deaf_t1 |= 1ULL << tx;
	} else {
		w->node[rx].deaf_t1 &= ~(1ULL << tx);
	}
}

const struct sim_tx *sim_medium_get(const struct onrp_sim *w, uint16_t slot, uint32_t id)
{
	return (slot < SIM_MAX_TX && id != 0 && w->tx[slot].id == id) ? &w->tx[slot] : NULL;
}
