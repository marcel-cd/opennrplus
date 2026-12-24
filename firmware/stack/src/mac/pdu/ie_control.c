// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Small control IEs — TS 103 636-4: Route Info (cl. 6.4.3.2), Radio
 * Device Status (6.4.3.13), Joining Information (6.4.3.17), Association
 * Control (6.4.3.18), Access Token (6.4.3.19) — and the OpenNR+
 * proprietary IEs (cl. 6.3.4 escape types): the time correction (T2) and
 * the airtime IE. Keep alive (6.4.3.14) and Configuration
 * Request (6.4.3.11) have no payload: pdu.c handles them.
 */

#include <onrp/mac/pdu.h>
#include <onrp/util.h>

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

int mac_enc_source_routing(const struct onrp_mac_source_routing *x, struct mac_wr *w)
{
	/* Fig. 6.4.3.16-1: Source Routing ID, Hop-limit (4) | reserved (4),
	 * Hop-count, Validity Time; codes above 19 reserved (Table
	 * 6.4.3.16-1). */
	TX_CHECK(long_id_valid(x->id) && x->hop_limit <= 15 && x->validity <= 19);
	w32(w, x->id);
	w8(w, (uint32_t)x->hop_limit << 4);
	w8(w, x->hop_count);
	w8(w, x->validity);
	return 0;
}

int mac_dec_source_routing(struct mac_rd *r, struct onrp_mac_source_routing *x)
{
	x->id = r32(r);
	x->hop_limit = r8(r) >> 4;
	x->hop_count = r8(r);
	x->validity = r8(r);
	RX_CHECK(long_id_valid(x->id) && x->validity <= 19);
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

int mac_enc_joining_info(const struct onrp_mac_joining_info *x, struct mac_wr *w)
{
	/* Fig. 6.4.3.17-1: Reserved (6 bits) | Number of EPs (2 bits, value
	 * n − 1), then each EP in 16 bits. */
	TX_CHECK(x->n_ep >= 1U && x->n_ep <= ONRP_MAC_JOIN_EP_MAX);
	w8(w, x->n_ep - 1U);
	for (unsigned int i = 0; i < x->n_ep; i++) {
		w16(w, x->ep[i]);
	}
	return 0;
}

int mac_dec_joining_info(struct mac_rd *r, struct onrp_mac_joining_info *x)
{
	/* The reserved bits are ignored (6.4.1). */
	x->n_ep = (uint8_t)((r8(r) & 0x03U) + 1U);
	for (unsigned int i = 0; i < x->n_ep; i++) {
		x->ep[i] = r16(r);
	}
	return 0;
}

/* OpenNR+ layout (impl.), see onrp/mac/ie.h: short form int8; normal
 * form sub-type octet + int32; tagged form sub-type octet + RV | SN +
 * int16. */
int mac_enc_time_corr(const struct onrp_mac_time_corr *x, bool is_short, struct mac_wr *w)
{
	if (is_short) {
		TX_CHECK(x->ticks >= INT8_MIN && x->ticks <= INT8_MAX && !x->has_ref);
		w8(w, (uint8_t)(int8_t)x->ticks);
		return 0;
	}
	if (x->has_ref) {
		TX_CHECK(x->ticks >= INT16_MIN && x->ticks <= INT16_MAX && x->ref_rv <= 3 &&
			 x->ref_sn <= 0x0FFF && x->joining <= ONRP_MAC_JOINING_OPEN);
		w8(w, ONRP_MAC_PROP_TIME_CORR_REF);
		w16(w, ((uint32_t)x->ref_rv << 14) | ((uint32_t)x->joining << 12) | x->ref_sn);
		w16(w, (uint16_t)(int16_t)x->ticks);
		return 0;
	}
	w8(w, ONRP_MAC_PROP_TIME_CORR);
	w32(w, (uint32_t)x->ticks);
	return 0;
}

int mac_dec_time_corr(struct mac_rd *r, bool is_short, struct onrp_mac_time_corr *x)
{
	uint8_t sub;

	/* x is zeroed by the caller (onrp_mac_ie_payload_decode). */
	if (is_short) {
		x->ticks = (int8_t)r8(r);
		return 0;
	}
	sub = r8(r);
	if (sub == ONRP_MAC_PROP_TIME_CORR) {
		x->ticks = (int32_t)r32(r);
		return 0;
	}
	if (sub == ONRP_MAC_PROP_TIME_CORR_REF) {
		uint16_t tag = r16(r);

		x->has_ref = true;
		x->ref_rv = (uint8_t)(tag >> 14);
		x->ref_sn = tag & 0x0FFFU;
		x->joining = (uint8_t)((tag >> 12) & 3U);
		if (x->joining > ONRP_MAC_JOINING_OPEN) {
			x->joining = ONRP_MAC_JOINING_NOT_SAID; /* reserved: ignored (6.4.1) */
		}
		x->ticks = (int16_t)r16(r);
		return 0;
	}
	/* Someone else's proprietary IE (or truncated: the caller reports
	 * that first). */
	return rd_short(r) ? 0 : -ENOTSUP;
}

int mac_enc_airtime(const struct onrp_mac_airtime_ie *x, struct mac_wr *w)
{
	TX_CHECK(x->length >= 1U && x->length <= 15U && x->listen_every >= 1U && x->mcs <= 11U);
	w8(w, ONRP_MAC_PROP_AIRTIME);
	w8(w, ((uint32_t)x->always_listen << 7) | x->length);
	w8(w, x->listen_every);
	w8(w, x->mcs); /* bits 0-3 the MCS, 4-7 reserved */
	return 0;
}

int mac_enc_route(const struct onrp_mac_route_ie *x, struct mac_wr *w)
{
	TX_CHECK(x->n_ch <= ONRP_MAC_ROUTE_CH_MAX);
	w8(w, ONRP_MAC_PROP_ROUTE);
	w8(w, ((uint32_t)x->route << 7) | ((uint32_t)x->need << 6) | x->n_ch);
	for (uint8_t i = 0; i < x->n_ch; i++) {
		TX_CHECK(x->ch[i] <= ONRP_MAC_CHANNEL_MAX);
		w16(w, x->ch[i]);
	}
	return 0;
}

int mac_enc_ask(const struct onrp_mac_ask_ie *x, struct mac_wr *w)
{
	w8(w, ONRP_MAC_PROP_ASK);
	w8(w, (uint32_t)x->plain << 7);
	w32(w, x->asker);
	w8(w, (uint8_t)x->rssi_dbm);
	return 0;
}

int mac_dec_escape(struct mac_rd *r, struct onrp_mac_ie_val *v)
{
	uint8_t o;

	/* v is zeroed by the caller; the sub-type octet first. */
	if (r->n < r->len && r->p[r->n] == ONRP_MAC_PROP_ASK) {
		(void)r8(r);
		v->prop = ONRP_MAC_PROP_ASK;
		v->ask.plain = (r8(r) >> 7) != 0; /* reserved bits ignored (6.4.1) */
		v->ask.asker = r32(r);
		v->ask.rssi_dbm = (int8_t)r8(r);
		return 0; /* truncated: the caller reports it */
	}
	if (r->n < r->len && r->p[r->n] == ONRP_MAC_PROP_ROUTE) {
		(void)r8(r);
		o = r8(r);
		v->prop = ONRP_MAC_PROP_ROUTE;
		v->route.route = (o >> 7) != 0;
		v->route.need = ((o >> 6) & 1U) != 0; /* reserved bits ignored (6.4.1) */
		v->route.n_ch = (uint8_t)ONRP_MIN(o & 0x07U, ONRP_MAC_ROUTE_CH_MAX);
		for (uint8_t i = 0; i < v->route.n_ch; i++) {
			v->route.ch[i] = r16(r) & 0x1FFFU;
		}
		return 0;
	}
	if (r->n >= r->len || r->p[r->n] != ONRP_MAC_PROP_AIRTIME) {
		return mac_dec_time_corr(r, false, &v->time_corr);
	}
	(void)r8(r);
	o = r8(r);
	v->prop = ONRP_MAC_PROP_AIRTIME;
	v->airtime.always_listen = (o >> 7) != 0;
	v->airtime.length = o & 0x0FU; /* bits 1-3 reserved: ignored (6.4.1) */
	v->airtime.listen_every = r8(r);
	v->airtime.mcs = r8(r) & 0x0FU; /* the network's (C2); reserved bits ignored */
	return 0; /* truncated: the caller reports it */
}

/* ---- Builder helpers (onrp/mac/pdu.h) ------------------------------------------- */

int onrp_mac_pdu_add_time_corr(struct onrp_mac_pdu_builder *b, int32_t ticks)
{
	struct onrp_mac_ie_val v = {
		.type = (ticks >= INT8_MIN && ticks <= INT8_MAX) ? ONRP_MAC_IE_SHORT1_ESCAPE
								  : ONRP_MAC_IE_ESCAPE,
		.time_corr.ticks = ticks,
	};

	return onrp_mac_pdu_add(b, &v);
}

int onrp_mac_pdu_add_time_corr_ref(struct onrp_mac_pdu_builder *b, uint16_t sn, uint8_t rv,
				    uint8_t joining, int32_t ticks)
{
	struct onrp_mac_ie_val v = {
		.type = ONRP_MAC_IE_ESCAPE,
		.time_corr = {.ticks = ONRP_CLAMP(ticks, INT16_MIN, INT16_MAX), .has_ref = true,
			      .ref_sn = sn & 0x0FFFU, .ref_rv = rv & 3U, .joining = joining},
	};

	return onrp_mac_pdu_add(b, &v);
}
