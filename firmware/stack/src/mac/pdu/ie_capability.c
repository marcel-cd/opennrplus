// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * RD Capability IE and RD capability short IE — TS 103 636-4
 * cl. 6.4.3.5, 6.4.3.15.
 */

#include "codec.h"

/* Table 6.4.3.5-1 code ranges (the rest reserved). */
static bool phy_cap_valid(const struct onrp_mac_phy_cap *c)
{
	return c->power_class <= 7 && c->max_nss_rx <= 3 && c->rx_tx_div <= 3 &&
	       c->rx_gain <= 8 && c->max_mcs <= 11 && c->soft_buffer <= 8 &&
	       c->harq_procs <= 3 && c->harq_fb_delay <= 6;
}

/* Octets 3-5 of the IE and of every extra PHY set: Reserved (0), RD
 * Power class (1-3), Max NSS for RX (4-5), RX for TX diversity (6-7);
 * RX Gain (0-3), Max MCS (4-7); Soft-buffer size (0-3), Num. of HARQ
 * processes (4-5), Reserved (6-7). NSS / TX diversity are 2 bits as in
 * the figure, not 3 as in the table (digest 9.3: only 2 fit). */
static void enc_phy_cap(const struct onrp_mac_phy_cap *c, struct mac_wr *w)
{
	w8(w, ((uint32_t)c->power_class << 4) | ((uint32_t)c->max_nss_rx << 2) | c->rx_tx_div);
	w8(w, ((uint32_t)c->rx_gain << 4) | c->max_mcs);
	w8(w, ((uint32_t)c->soft_buffer << 4) | ((uint32_t)c->harq_procs << 2));
}

static void dec_phy_cap(struct mac_rd *r, struct onrp_mac_phy_cap *c)
{
	uint8_t o = r8(r);

	c->power_class = (o >> 4) & 0x7;
	c->max_nss_rx = (o >> 2) & 0x3;
	c->rx_tx_div = o & 0x3;
	o = r8(r);
	c->rx_gain = o >> 4;
	c->max_mcs = o & 0xF;
	o = r8(r);
	c->soft_buffer = o >> 4;
	c->harq_procs = (o >> 2) & 0x3;
}

/* μ codes 1, 2, 4, 8; β codes 1, 2, 4, 8, 12, 16 (rest reserved). */
static bool ext_valid(const struct onrp_mac_phy_cap_ext *e)
{
	return e->mu <= 3 && e->beta <= 5 && phy_cap_valid(&e->cap);
}

/* Release 0 and 5.. reserved, operating modes 11 reserved, MAC security
 * 2.. reserved, DLC service type 5.. reserved. */
static bool rd_cap_valid(const struct onrp_mac_rd_cap *x)
{
	return x->release >= 1 && x->release <= 4 && x->op_modes <= ONRP_MAC_OP_FT_PT &&
	       x->mac_security <= 1 && x->dlc_service <= 4 && phy_cap_valid(&x->phy);
}

int mac_enc_rd_cap(const struct onrp_mac_rd_cap *x, struct mac_wr *w)
{
	TX_CHECK(x->n_ext <= ONRP_MAC_RD_CAP_MAX_EXT && rd_cap_valid(x));
	for (uint8_t i = 0; i < x->n_ext; i++) {
		TX_CHECK(ext_valid(&x->ext[i]));
	}

	/* Fig. 6.4.3.5-1 octet 0: Number of PHY capabilities (0-2), Release
	 * (3-7). Octet 1: Reserved (0-1), GroupAs. (2), Paging (3),
	 * Operating modes (4-5), Mesh (6), Schedul. (7). Octet 2: MAC
	 * security (0-2), DLC service type (3-5), Reserved (6-7). */
	w8(w, ((uint32_t)x->n_ext << 5) | x->release);
	w8(w, ((uint32_t)x->group_assignment << 5) | ((uint32_t)x->paging << 4) |
		      ((uint32_t)x->op_modes << 2) | ((uint32_t)x->mesh << 1) | x->scheduled);
	w8(w, ((uint32_t)x->mac_security << 5) | ((uint32_t)x->dlc_service << 2));
	enc_phy_cap(&x->phy, w);
	/* Octet 6: HARQ feedback delay (0-3), D_Delay (4), HalfDup (5), Reserved. */
	w8(w, ((uint32_t)x->phy.harq_fb_delay << 4) | ((uint32_t)x->d_delay << 3) |
		      ((uint32_t)x->half_dup << 2));
	for (uint8_t i = 0; i < x->n_ext; i++) {
		const struct onrp_mac_phy_cap_ext *e = &x->ext[i];

		/* μ (0-2), β (3-6), Reserved (7); octets as 3-5; HARQ
		 * feedback delay (0-3), Reserved (4-7). */
		w8(w, ((uint32_t)e->mu << 5) | ((uint32_t)e->beta << 1));
		enc_phy_cap(&e->cap, w);
		w8(w, (uint32_t)e->cap.harq_fb_delay << 4);
	}
	return 0;
}

int mac_dec_rd_cap(struct mac_rd *r, struct onrp_mac_rd_cap *x)
{
	uint8_t o = r8(r);
	bool ok;

	x->n_ext = o >> 5;
	x->release = o & 0x1F;
	o = r8(r);
	x->group_assignment = (o >> 5) & 1;
	x->paging = (o >> 4) & 1;
	x->op_modes = (o >> 2) & 0x3;
	x->mesh = (o >> 1) & 1;
	x->scheduled = o & 1;
	o = r8(r);
	x->mac_security = o >> 5;
	x->dlc_service = (o >> 2) & 0x7;
	dec_phy_cap(r, &x->phy);
	o = r8(r);
	x->phy.harq_fb_delay = o >> 4;
	x->d_delay = (o >> 3) & 1;
	x->half_dup = (o >> 2) & 1;
	ok = rd_cap_valid(x);
	for (uint8_t i = 0; i < x->n_ext; i++) {
		struct onrp_mac_phy_cap_ext *e = &x->ext[i];

		o = r8(r);
		e->mu = o >> 5;
		e->beta = (o >> 1) & 0xF;
		dec_phy_cap(r, &e->cap);
		e->cap.harq_fb_delay = r8(r) >> 4;
		ok = ok && ext_valid(e);
	}
	RX_CHECK(ok);
	return 0;
}

int mac_enc_rd_cap_short(const struct onrp_mac_rd_cap_short *x, struct mac_wr *w)
{
	TX_CHECK(x->max_mcs <= 3 && x->harq_fb_delay <= 6);
	/* Fig. 6.4.3.15-1: Max MCS (0-1), CB_MC (2), HARQ feedback delay
	 * (3-6, Table 6.4.3.5-1 coding), DWA (7). */
	w8(w, ((uint32_t)x->max_mcs << 6) | ((uint32_t)x->cb_mc << 5) |
		      ((uint32_t)x->harq_fb_delay << 1) | x->dwa);
	return 0;
}

int mac_dec_rd_cap_short(struct mac_rd *r, struct onrp_mac_rd_cap_short *x)
{
	uint8_t o = r8(r);

	x->max_mcs = o >> 6;
	x->cb_mc = (o >> 5) & 1;
	x->harq_fb_delay = (o >> 1) & 0xF;
	x->dwa = o & 1;
	RX_CHECK(x->harq_fb_delay <= 6);
	return 0;
}
