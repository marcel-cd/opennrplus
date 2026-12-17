// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Association Request / Response / Release and Reconfiguration Request
 * / Response messages — TS 103 636-4 cl. 6.4.2.4 … 6.4.2.8.
 */

#include "codec.h"

#define HARQ_DELAY_MAX 30U /* Table 6.4.2.4-1: MAX HARQ Re-TX code 31 reserved */

/* Table 6.4.2.2-1 (FT-mode fields of the request). */
static bool periods_valid(uint8_t nb, uint8_t cb)
{
	return nb <= 6 && cb <= 10;
}

/* Flow ID = IE type of a flow (Table 6.3.4-2: 000001..000110). */
static bool flow_id_valid(uint8_t id)
{
	return id >= ONRP_MAC_IE_HLS_FLOW1 && id <= ONRP_MAC_IE_UP_FLOW4;
}

/* HARQ octet: HARQ Processes (bits 0-2), MAX HARQ Re-TX / Re-RX (3-7). */
static void enc_harq(const struct onrp_mac_harq_cfg *c, struct mac_wr *w)
{
	w8(w, ((uint32_t)c->processes << 5) | c->max_retx_delay);
}

static bool harq_valid(const struct onrp_mac_harq_cfg *c)
{
	return c->processes <= 7 && c->max_retx_delay <= HARQ_DELAY_MAX;
}

static void dec_harq(struct mac_rd *r, struct onrp_mac_harq_cfg *c)
{
	uint8_t o = r8(r);

	c->processes = o >> 5;
	c->max_retx_delay = o & 0x1F;
}

/* Flow ID octets: Reserved (2), Flow ID (6). */
static int enc_flows(const uint8_t *ids, uint8_t n, struct mac_wr *w)
{
	for (uint8_t i = 0; i < n; i++) {
		TX_CHECK(flow_id_valid(ids[i]));
	}
	for (uint8_t i = 0; i < n; i++) {
		w8(w, ids[i]);
	}
	return 0;
}

static bool dec_flows(struct mac_rd *r, uint8_t *ids, uint8_t n)
{
	bool ok = true;

	for (uint8_t i = 0; i < n; i++) {
		ids[i] = r8(r) & 0x3F;
		ok = ok && flow_id_valid(ids[i]);
	}
	return ok;
}

int mac_enc_assoc_req(const struct onrp_mac_assoc_req *x, struct mac_wr *w)
{
	/* Table 6.4.2.4-2: 111 reserved; Number of Flows 111 "shall not be set". */
	TX_CHECK(x->setup_cause <= ONRP_MAC_SETUP_PAGING_RESPONSE);
	TX_CHECK(x->n_flows <= ONRP_MAC_MAX_FLOWS);
	TX_CHECK(harq_valid(&x->harq_tx) && harq_valid(&x->harq_rx));
	/* Current belongs to the FT-mode fields. */
	TX_CHECK(x->ft_mode || !x->current);
	TX_CHECK(!x->ft_mode || (periods_valid(x->nb_period, x->cb_period) &&
				 x->next_cluster_channel <= ONRP_MAC_CHANNEL_MAX));
	TX_CHECK(!x->current || x->current_cluster_channel <= ONRP_MAC_CHANNEL_MAX);

	/* Fig. 6.4.2.4-1 octet 0: Setup cause (0-2), Number of Flows (3-5),
	 * Power const (6), FT mode (7). Octet 1: Current (0), Reserved. */
	w8(w, ((uint32_t)x->setup_cause << 5) | ((uint32_t)x->n_flows << 2) |
		      ((uint32_t)x->power_const << 1) | x->ft_mode);
	w8(w, (uint32_t)x->current << 7);
	enc_harq(&x->harq_tx, w);
	enc_harq(&x->harq_rx, w);
	if (enc_flows(x->flow_ids, x->n_flows, w) != 0) {
		return -EINVAL;
	}
	if (x->ft_mode) {
		/* NB period (4) / CB period (4), Next Cluster Channel, Time to
		 * next (from the receiving FT's previous Cluster Beacon),
		 * [Current Cluster Channel]. */
		w8(w, ((uint32_t)x->nb_period << 4) | x->cb_period);
		w_channel(w, x->next_cluster_channel);
		w32(w, x->time_to_next_us);
		if (x->current) {
			w_channel(w, x->current_cluster_channel);
		}
	}
	return 0;
}

int mac_dec_assoc_req(struct mac_rd *r, struct onrp_mac_assoc_req *x)
{
	uint8_t o = r8(r);
	bool ok;

	x->setup_cause = o >> 5;
	x->n_flows = (o >> 2) & 0x7;
	x->power_const = (o >> 1) & 1;
	x->ft_mode = o & 1;
	/* Current only qualifies the FT-mode fields; without FT mode the
	 * bit is ignored (impl.). */
	o = r8(r);
	x->current = x->ft_mode && (o >> 7);
	dec_harq(r, &x->harq_tx);
	dec_harq(r, &x->harq_rx);
	RX_CHECK(x->setup_cause != 7 && x->n_flows != 7);
	ok = dec_flows(r, x->flow_ids, x->n_flows);
	if (x->ft_mode) {
		o = r8(r);
		x->nb_period = o >> 4;
		x->cb_period = o & 0xF;
		x->next_cluster_channel = r_channel(r);
		x->time_to_next_us = r32(r);
		if (x->current) {
			x->current_cluster_channel = r_channel(r);
		}
		ok = ok && periods_valid(x->nb_period, x->cb_period);
	}
	RX_CHECK(ok && harq_valid(&x->harq_tx) && harq_valid(&x->harq_rx));
	return 0;
}

int mac_enc_assoc_resp(const struct onrp_mac_assoc_resp *x, struct mac_wr *w)
{
	if (!x->accepted) {
		TX_CHECK(x->reject_cause <= ONRP_MAC_REJECT_SECURITY_ERROR);
		TX_CHECK(x->reject_timer <= 8);
		/* cl. 6.4.2.5: a reject carries only octet 1; bits 1-7 of
		 * octet 0 are ignored by the receiver, sent as 0. */
		w8(w, 0);
		/* Table 6.4.2.5-2: Reject Cause (0-3), Reject Timer (4-7). */
		w8(w, ((uint32_t)x->reject_cause << 4) | x->reject_timer);
		return 0;
	}

	TX_CHECK(x->n_flows <= ONRP_MAC_FLOWS_ALL);
	TX_CHECK(!x->harq_mod || (harq_valid(&x->harq_rx) && harq_valid(&x->harq_tx)));
	TX_CHECK(!x->group || (x->group_id <= 0x7F && x->resource_tag <= 0x7F));
	/* Fig. 6.4.2.5-1 octet 0: ACK/NACK (0), Reserved (1), HARQ-mod (2),
	 * Number of flows (3-5), Group (6), Reserved (7). */
	w8(w, 0x80U | ((uint32_t)x->harq_mod << 5) | ((uint32_t)x->n_flows << 2) |
		      ((uint32_t)x->group << 1));
	if (x->harq_mod) {
		enc_harq(&x->harq_rx, w); /* RX octet first in the response */
		enc_harq(&x->harq_tx, w);
	}
	if (x->n_flows != ONRP_MAC_FLOWS_ALL &&
	    enc_flows(x->flow_ids, x->n_flows, w) != 0) {
		return -EINVAL;
	}
	if (x->group) {
		w8(w, x->group_id);     /* Reserved (1), Group ID (7) */
		w8(w, x->resource_tag); /* Reserved (1), Resource Tag (7) */
	}
	return 0;
}

int mac_dec_assoc_resp(struct mac_rd *r, struct onrp_mac_assoc_resp *x)
{
	uint8_t o = r8(r);
	bool ok = true;

	x->accepted = o >> 7;
	if (!x->accepted) {
		o = r8(r);
		x->reject_cause = o >> 4;
		x->reject_timer = o & 0xF;
		RX_CHECK(x->reject_cause <= ONRP_MAC_REJECT_SECURITY_ERROR);
		RX_CHECK(x->reject_timer <= 8);
		return 0;
	}
	x->harq_mod = (o >> 5) & 1;
	x->n_flows = (o >> 2) & 0x7;
	x->group = (o >> 1) & 1;
	if (x->harq_mod) {
		dec_harq(r, &x->harq_rx);
		dec_harq(r, &x->harq_tx);
		ok = harq_valid(&x->harq_rx) && harq_valid(&x->harq_tx);
	}
	if (x->n_flows != ONRP_MAC_FLOWS_ALL) {
		ok = dec_flows(r, x->flow_ids, x->n_flows) && ok;
	}
	if (x->group) {
		x->group_id = r8(r) & 0x7F;
		x->resource_tag = r8(r) & 0x7F;
	}
	RX_CHECK(ok);
	return 0;
}

/* Table 6.4.2.6-1: 11, 14 and 15 reserved. */
static bool release_cause_valid(uint8_t c)
{
	return c <= ONRP_MAC_RELEASE_OTHER && c != 11;
}

int mac_enc_assoc_release(const struct onrp_mac_assoc_release *x, struct mac_wr *w)
{
	TX_CHECK(release_cause_valid(x->cause));
	w8(w, (uint32_t)x->cause << 4); /* Fig. 6.4.2.6-1: cause (0-3), Reserved (4-7) */
	return 0;
}

int mac_dec_assoc_release(struct mac_rd *r, struct onrp_mac_assoc_release *x)
{
	x->cause = r8(r) >> 4;
	RX_CHECK(release_cause_valid(x->cause));
	return 0;
}

/* Request: Number of flows 111 "shall not be set"; response: 111 = all
 * accepted (Tables 6.4.2.7-1, 6.4.2.8-1). */
int mac_enc_reconfig(const struct onrp_mac_reconfig *x, bool response, struct mac_wr *w)
{
	uint8_t max = response ? ONRP_MAC_FLOWS_ALL : ONRP_MAC_MAX_FLOWS;
	uint8_t n = x->n_flows == ONRP_MAC_FLOWS_ALL ? 0 : x->n_flows;

	TX_CHECK(x->n_flows <= max && x->radio_resource <= ONRP_MAC_RR_RES_ALLOC_IE);
	TX_CHECK(!x->tx_harq || harq_valid(&x->harq_tx));
	TX_CHECK(!x->rx_harq || harq_valid(&x->harq_rx));
	for (uint8_t i = 0; i < n; i++) {
		TX_CHECK(flow_id_valid(x->flows[i].flow_id));
	}
	/* Fig. 6.4.2.7-1 octet 0: TX HARQ (0), RX HARQ (1), RD Capability
	 * (2), Number of flows (3-5), Radio Resource (6-7). */
	w8(w, ((uint32_t)x->tx_harq << 7) | ((uint32_t)x->rx_harq << 6) |
		      ((uint32_t)x->rd_capability << 5) | ((uint32_t)x->n_flows << 2) |
		      x->radio_resource);
	/* Figure order: TX octet, then RX octet (the tables list "HARQ
	 * Process TX" twice, digest 9.8). */
	if (x->tx_harq) {
		enc_harq(&x->harq_tx, w);
	}
	if (x->rx_harq) {
		enc_harq(&x->harq_rx, w);
	}
	for (uint8_t i = 0; i < n; i++) {
		/* Setup/Release (0), Reserved (1), Flow ID (2-7). */
		w8(w, ((uint32_t)x->flows[i].release << 7) | x->flows[i].flow_id);
	}
	return 0;
}

int mac_dec_reconfig(struct mac_rd *r, bool response, struct onrp_mac_reconfig *x)
{
	uint8_t o = r8(r);
	bool ok = true;

	x->tx_harq = o >> 7;
	x->rx_harq = (o >> 6) & 1;
	x->rd_capability = (o >> 5) & 1;
	x->n_flows = (o >> 2) & 0x7;
	x->radio_resource = o & 0x3;
	if (x->tx_harq) {
		dec_harq(r, &x->harq_tx);
		ok = harq_valid(&x->harq_tx);
	}
	if (x->rx_harq) {
		dec_harq(r, &x->harq_rx);
		ok = ok && harq_valid(&x->harq_rx);
	}
	if (x->n_flows == ONRP_MAC_FLOWS_ALL) {
		RX_CHECK(response && ok);
		return 0;
	}
	for (uint8_t i = 0; i < x->n_flows; i++) {
		o = r8(r);
		x->flows[i].release = o >> 7;
		x->flows[i].flow_id = o & 0x3F;
		ok = ok && flow_id_valid(x->flows[i].flow_id);
	}
	RX_CHECK(ok);
	return 0;
}
