// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Network Beacon and Cluster Beacon messages — TS 103 636-4 cl. 6.4.2.2,
 * 6.4.2.3.
 */

#include "codec.h"

#define NB_PERIOD_MAX 6U  /* Table 6.4.2.2-1: 7..15 reserved */
#define CB_PERIOD_MAX 10U /* Table 6.4.2.2-1: 11..15 reserved */

/* Table 6.2.1-3b: codes 0000..0011 reserved for Clusters Max TX Power. */
static bool cluster_tx_power_valid(uint8_t code)
{
	return code >= 4 && code <= 15;
}

static bool periods_valid(uint8_t nb, uint8_t cb)
{
	return nb <= NB_PERIOD_MAX && cb <= CB_PERIOD_MAX;
}

int mac_enc_network_beacon(const struct onrp_mac_network_beacon *x, struct mac_wr *w)
{
	TX_CHECK(periods_valid(x->nb_period, x->cb_period));
	TX_CHECK(x->n_nb_channels <= 3);
	TX_CHECK(x->next_cluster_channel <= ONRP_MAC_CHANNEL_MAX);
	TX_CHECK(!x->tx_power || cluster_tx_power_valid(x->clusters_max_tx_power));
	TX_CHECK(!x->current || x->current_cluster_channel <= ONRP_MAC_CHANNEL_MAX);
	for (uint8_t i = 0; i < x->n_nb_channels; i++) {
		TX_CHECK(x->nb_channels[i] <= ONRP_MAC_CHANNEL_MAX);
	}

	/* Fig. 6.4.2.2-1 octet 0: Reserved (0-2), TX power (3), Power
	 * const (4), Current (5), Network beacon channels (6-7). */
	w8(w, ((uint32_t)x->tx_power << 4) | ((uint32_t)x->power_const << 3) |
		      ((uint32_t)x->current << 2) | x->n_nb_channels);
	/* Octet 1: Network Beacon period (0-3), Cluster Beacon period (4-7). */
	w8(w, ((uint32_t)x->nb_period << 4) | x->cb_period);
	/* Reserved (3) / Next Cluster Channel (13); Time to next (32). */
	w_channel(w, x->next_cluster_channel);
	w32(w, x->time_to_next_us);
	if (x->tx_power) {
		w8(w, x->clusters_max_tx_power); /* Reserved (4), power (4) */
	}
	if (x->current) {
		w_channel(w, x->current_cluster_channel);
	}
	for (uint8_t i = 0; i < x->n_nb_channels; i++) {
		w_channel(w, x->nb_channels[i]);
	}
	return 0;
}

int mac_dec_network_beacon(struct mac_rd *r, struct onrp_mac_network_beacon *x)
{
	uint8_t o = r8(r);

	x->tx_power = (o >> 4) & 1;
	x->power_const = (o >> 3) & 1;
	x->current = (o >> 2) & 1;
	x->n_nb_channels = o & 0x3;
	o = r8(r);
	x->nb_period = o >> 4;
	x->cb_period = o & 0xF;
	x->next_cluster_channel = r_channel(r);
	x->time_to_next_us = r32(r);
	if (x->tx_power) {
		x->clusters_max_tx_power = r8(r) & 0xF;
	}
	if (x->current) {
		x->current_cluster_channel = r_channel(r);
	}
	for (uint8_t i = 0; i < x->n_nb_channels; i++) {
		x->nb_channels[i] = r_channel(r);
	}
	RX_CHECK(periods_valid(x->nb_period, x->cb_period));
	RX_CHECK(!x->tx_power || cluster_tx_power_valid(x->clusters_max_tx_power));
	return 0;
}

int mac_enc_cluster_beacon(const struct onrp_mac_cluster_beacon *x, struct mac_wr *w)
{
	TX_CHECK(periods_valid(x->nb_period, x->cb_period));
	TX_CHECK(x->count_to_trigger <= 15 && x->rel_quality <= 3 && x->min_quality <= 3);
	TX_CHECK(!x->tx_power || cluster_tx_power_valid(x->clusters_max_tx_power));
	TX_CHECK(!x->next_channel || x->next_cluster_channel <= ONRP_MAC_CHANNEL_MAX);

	/* Fig. 6.4.2.3-1 octet 0: SFN. Octet 1: Reserved (0-2), TX power
	 * (3), Power const (4), FO (5), Next Channel (6), TimeToNext (7). */
	w8(w, x->sfn);
	w8(w, ((uint32_t)x->tx_power << 4) | ((uint32_t)x->power_const << 3) |
		      ((uint32_t)x->fo << 2) | ((uint32_t)x->next_channel << 1) |
		      x->time_to_next);
	w8(w, ((uint32_t)x->nb_period << 4) | x->cb_period);
	/* Octet 3: countToTrigger (0-3), RelQuality (4-5), MinQuality (6-7). */
	w8(w, ((uint32_t)x->count_to_trigger << 4) | ((uint32_t)x->rel_quality << 2) |
		      x->min_quality);
	if (x->tx_power) {
		w8(w, x->clusters_max_tx_power); /* Reserved (4), power (4) */
	}
	if (x->fo) {
		w8(w, x->frame_offset); /* 8-bit version, μ ≤ 4 */
	}
	if (x->next_channel) {
		w_channel(w, x->next_cluster_channel);
	}
	if (x->time_to_next) {
		w32(w, x->time_to_next_us);
	}
	return 0;
}

int mac_dec_cluster_beacon(struct mac_rd *r, struct onrp_mac_cluster_beacon *x)
{
	uint8_t o;

	x->sfn = r8(r);
	o = r8(r);
	x->tx_power = (o >> 4) & 1;
	x->power_const = (o >> 3) & 1;
	x->fo = (o >> 2) & 1;
	x->next_channel = (o >> 1) & 1;
	x->time_to_next = o & 1;
	o = r8(r);
	x->nb_period = o >> 4;
	x->cb_period = o & 0xF;
	o = r8(r);
	/* countToTrigger: all 16 codes are assigned although the table also
	 * says "Reserved" (digest 9.8) — all accepted. */
	x->count_to_trigger = o >> 4;
	x->rel_quality = (o >> 2) & 0x3;
	x->min_quality = o & 0x3;
	if (x->tx_power) {
		x->clusters_max_tx_power = r8(r) & 0xF;
	}
	if (x->fo) {
		x->frame_offset = r8(r);
	}
	if (x->next_channel) {
		x->next_cluster_channel = r_channel(r);
	}
	if (x->time_to_next) {
		x->time_to_next_us = r32(r);
	}
	RX_CHECK(periods_valid(x->nb_period, x->cb_period));
	RX_CHECK(!x->tx_power || cluster_tx_power_valid(x->clusters_max_tx_power));
	return 0;
}
