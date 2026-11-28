// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Small control IEs — TS 103 636-4: Route Info (cl. 6.4.3.2), Radio
 * Device Status (6.4.3.13), Association Control (6.4.3.18), Access
 * Token (6.4.3.19) — and the OpenNR+ proprietary time correction (T2,
 * cl. 6.3.4 escape types). Keep alive (6.4.3.14) and Configuration
 * Request (6.4.3.11) have no payload: pdu.c handles them.
 */

#include "codec.h"

int mac_enc_route_info(const struct onrp_mac_route_info *x, struct mac_wr *w)
{
	/* Fig. 6.4.3.2-1: Sink Address (Long RD ID), Route Cost, App SN. */
	TX_CHECK(long_id_valid(x->sink_addr));
	w32(w, x->sink_addr);
	w8(w, x->route_cost);
	w8(w, x->app_seq);
	return 0;
}

int mac_dec_route_info(struct mac_rd *r, struct onrp_mac_route_info *x)
{
	x->sink_addr = r32(r);
	x->route_cost = r8(r);
	x->app_seq = r8(r);
	RX_CHECK(long_id_valid(x->sink_addr));
	return 0;
}

/* Table 6.4.3.13-1: status 00 / 11 reserved, duration 1100.. reserved. */
static bool rd_status_valid(const struct onrp_mac_rd_status *x)
{
	return (x->status == ONRP_MAC_RD_STATUS_MEMORY_FULL ||
		x->status == ONRP_MAC_RD_STATUS_NORMAL) &&
	       x->duration <= 11;
}

int mac_enc_rd_status(const struct onrp_mac_rd_status *x, struct mac_wr *w)
{
	TX_CHECK(rd_status_valid(x));
	/* Fig. 6.4.3.13-1: Reserved (0), Association (1), Status flag (2-3),
	 * Duration (4-7). */
	w8(w, ((uint32_t)x->association << 6) | ((uint32_t)x->status << 4) | x->duration);
	return 0;
}

int mac_dec_rd_status(struct mac_rd *r, struct onrp_mac_rd_status *x)
{
	uint8_t o = r8(r);

	x->association = (o >> 6) & 1;
	x->status = (o >> 4) & 0x3;
	x->duration = o & 0xF;
	RX_CHECK(rd_status_valid(x));
	return 0;
}

int mac_enc_assoc_ctrl(const struct onrp_mac_assoc_ctrl *x, struct mac_wr *w)
{
	/* Table 6.4.3.18-1: DLdataReception 110.. reserved, ULPeriod 1100.. reserved. */
	TX_CHECK(x->dl_data_reception <= 5 && x->ul_period <= 11);
	/* Fig. 6.4.3.18-1: CB_M (0), DLdataReception (1-3), ULPeriod (4-7). */
	w8(w, ((uint32_t)x->cb_m << 7) | ((uint32_t)x->dl_data_reception << 4) | x->ul_period);
	return 0;
}

int mac_dec_assoc_ctrl(struct mac_rd *r, struct onrp_mac_assoc_ctrl *x)
{
	uint8_t o = r8(r);

	x->cb_m = o >> 7;
	x->dl_data_reception = (o >> 4) & 0x7;
	x->ul_period = o & 0xF;
	RX_CHECK(x->dl_data_reception <= 5 && x->ul_period <= 11);
	return 0;
}

int mac_enc_access_token(const struct onrp_mac_access_token *x, struct mac_wr *w)
{
	w32(w, x->nonce); /* Fig. 6.4.3.19-1: 32-bit nonce */
	return 0;
}

int mac_dec_access_token(struct mac_rd *r, struct onrp_mac_access_token *x)
{
	x->nonce = r32(r);
	return 0;
}

/* OpenNR+ layout (impl.), see onrp/mac/ie.h: short form int8; normal
 * form sub-type octet + int32. */
int mac_enc_time_corr(const struct onrp_mac_time_corr *x, bool is_short, struct mac_wr *w)
{
	if (is_short) {
		TX_CHECK(x->ticks >= INT8_MIN && x->ticks <= INT8_MAX);
		w8(w, (uint8_t)(int8_t)x->ticks);
		return 0;
	}
	w8(w, ONRP_MAC_PROP_TIME_CORR);
	w32(w, (uint32_t)x->ticks);
	return 0;
}

int mac_dec_time_corr(struct mac_rd *r, bool is_short, struct onrp_mac_time_corr *x)
{
	if (is_short) {
		x->ticks = (int8_t)r8(r);
		return 0;
	}
	if (r8(r) != ONRP_MAC_PROP_TIME_CORR) {
		/* Someone else's proprietary IE (or truncated: the caller
		 * reports that first). */
		return rd_short(r) ? 0 : -ENOTSUP;
	}
	x->ticks = (int32_t)r32(r);
	return 0;
}
