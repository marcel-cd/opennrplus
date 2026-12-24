// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core: what a cell says of itself in its sealed
 * answers, and what a PT believes of its parent (rule S1). Not an API;
 * included by data_priv.h.
 */

#ifndef ONRP_MAC_WORD_PRIV_H_
#define ONRP_MAC_WORD_PRIV_H_

#include <stdbool.h>
#include <stdint.h>

/* ---- ft_word.c ------------------------------------------------------------------ */

/* A link begins: before its first answer. */
void mac_ft_word_begin(const struct onrp_mac *mac, struct onrp_mac_child *c);
/* The child's next control answer into r; its length, < 0: not built. */
int mac_ft_word_build(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_resp *r);
/* The answer prepared for the child no longer says what is so now, or
 * names the next beacon: built again right before its uplink. */
bool mac_ft_word_stale(struct onrp_mac *mac, const struct onrp_mac_child *c);
/* The answer r went out; the child sent a keep-alive now. */
void mac_ft_word_went(struct onrp_mac_child *c, const struct onrp_mac_resp *r);
void mac_ft_word_asked(struct onrp_mac_child *c, uint64_t now);

/* ---- pt_word.c ------------------------------------------------------------------ */

/* Its link is sealed, with a slot; its parent gave its route sealed on it,
 * so beacons only hint. */
bool mac_pt_sealed(const struct onrp_mac *mac);
bool mac_pt_vouched(const struct onrp_mac *mac);
/* What a Cluster Beacon of the parent (the first in the window) and an
 * opened PDU from it say. */
void mac_pt_word_beacon(struct onrp_mac *mac, const struct mac_beacon *b,
			const struct onrp_phy_rx_info *rx);
void mac_pt_word_answer(struct onrp_mac *mac, const struct mac_dpdu_rx *dp,
			const struct onrp_phy_rx_info *rx);
/* pt_cb.c: the parent's sealed Cluster Beacon IE, in a packet that started
 * at t0, gave its period and its next Cluster Beacon. pt_grid.c: a period
 * code in frames. */
void mac_pt_cb_told(struct onrp_mac *mac, const struct onrp_mac_cluster_beacon *cb, uint64_t t0);
uint32_t mac_pt_period_frames(uint8_t code, uint32_t fallback);

#endif /* ONRP_MAC_WORD_PRIV_H_ */
