// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC PDU (TS 103 636-4 cl. 6.3.1): payload dispatch by IE type, the
 * PDU builder and the parser entry points.
 */

#include <string.h>

#include <onrp/mac/pdu.h>

#include "codec.h"

/* ---- Dispatch -------------------------------------------------------------------- */

static int ie_encode(const struct onrp_mac_ie_val *v, struct mac_wr *w)
{
	switch (v->type) {
	case ONRP_MAC_IE_NETWORK_BEACON:
		return mac_enc_network_beacon(&v->nb, w);
	case ONRP_MAC_IE_CLUSTER_BEACON:
		return mac_enc_cluster_beacon(&v->cb, w);
	case ONRP_MAC_IE_ASSOC_REQ:
		return mac_enc_assoc_req(&v->assoc_req, w);
	case ONRP_MAC_IE_ASSOC_RESP:
		return mac_enc_assoc_resp(&v->assoc_resp, w);
	case ONRP_MAC_IE_ASSOC_RELEASE:
		return mac_enc_assoc_release(&v->assoc_rel, w);
	case ONRP_MAC_IE_RECONFIG_REQ:
		return mac_enc_reconfig(&v->reconfig, false, w);
	case ONRP_MAC_IE_RECONFIG_RESP:
		return mac_enc_reconfig(&v->reconfig, true, w);
	case ONRP_MAC_IE_SEC_INFO:
		return mac_enc_sec_info(&v->sec_info, w);
	case ONRP_MAC_IE_ROUTE_INFO:
		return mac_enc_route_info(&v->route_info, w);
	case ONRP_MAC_IE_LOAD_INFO:
		return mac_enc_load_info(&v->load_info, w);
	case ONRP_MAC_IE_SOURCE_ROUTING:
		return mac_enc_source_routing(&v->sr, w);
	case ONRP_MAC_IE_RES_ALLOC:
		return mac_enc_res_alloc(&v->res_alloc, w);
	case ONRP_MAC_IE_RACH:
		return mac_enc_rach(&v->rach, w);
	case ONRP_MAC_IE_RD_CAP:
		return mac_enc_rd_cap(&v->rd_cap, w);
	case ONRP_MAC_IE_ACCESS_TOKEN:
		return mac_enc_access_token(&v->access_token, w);
	case ONRP_MAC_IE_JOINING_INFO:
		return mac_enc_joining_info(&v->joining_info, w);
	case ONRP_MAC_IE_ESCAPE:
		return v->prop == ONRP_MAC_PROP_AIRTIME ? mac_enc_airtime(&v->airtime, w)
		       : v->prop == ONRP_MAC_PROP_ROUTE ? mac_enc_route(&v->route, w)
		       : v->prop == ONRP_MAC_PROP_ASK   ? mac_enc_ask(&v->ask, w)
							: mac_enc_time_corr(&v->time_corr, false, w);
	case ONRP_MAC_IE_SHORT1_ESCAPE:
		return mac_enc_time_corr(&v->time_corr, true, w);
	case ONRP_MAC_IE_RD_STATUS:
		return mac_enc_rd_status(&v->rd_status, w);
	case ONRP_MAC_IE_RD_CAP_SHORT:
		return mac_enc_rd_cap_short(&v->rd_cap_short, w);
	case ONRP_MAC_IE_ASSOC_CTRL:
		return mac_enc_assoc_ctrl(&v->assoc_ctrl, w);
	case ONRP_MAC_IE_CONFIG_REQ:     /* cl. 6.4.3.11: zero length */
	case ONRP_MAC_IE_KEEP_ALIVE:     /* cl. 6.4.3.14: zero length */
	case ONRP_MAC_IE_SEC_INFO_SHORT: /* cl. 5.9.1.3: payload length 0 option */
		return 0;
	default:
		return -EINVAL;
	}
}

int onrp_mac_ie_payload_encode(const struct onrp_mac_ie_val *v, uint8_t *buf, size_t cap)
{
	struct mac_wr w = {buf, cap, 0};
	int err;

	if (v == NULL) {
		return -EINVAL;
	}
	err = ie_encode(v, &w);
	return err ? err : wr_end(&w);
}

static int ie_decode(uint8_t type, struct mac_rd *r, struct onrp_mac_ie_val *v)
{
	switch (type) {
	case ONRP_MAC_IE_NETWORK_BEACON:
		return mac_dec_network_beacon(r, &v->nb);
	case ONRP_MAC_IE_CLUSTER_BEACON:
		return mac_dec_cluster_beacon(r, &v->cb);
	case ONRP_MAC_IE_ASSOC_REQ:
		return mac_dec_assoc_req(r, &v->assoc_req);
	case ONRP_MAC_IE_ASSOC_RESP:
		return mac_dec_assoc_resp(r, &v->assoc_resp);
	case ONRP_MAC_IE_ASSOC_RELEASE:
		return mac_dec_assoc_release(r, &v->assoc_rel);
	case ONRP_MAC_IE_RECONFIG_REQ:
		return mac_dec_reconfig(r, false, &v->reconfig);
	case ONRP_MAC_IE_RECONFIG_RESP:
		return mac_dec_reconfig(r, true, &v->reconfig);
	case ONRP_MAC_IE_SEC_INFO:
		return mac_dec_sec_info(r, &v->sec_info);
	case ONRP_MAC_IE_ROUTE_INFO:
		return mac_dec_route_info(r, &v->route_info);
	case ONRP_MAC_IE_LOAD_INFO:
		return mac_dec_load_info(r, &v->load_info);
	case ONRP_MAC_IE_SOURCE_ROUTING:
		return mac_dec_source_routing(r, &v->sr);
	case ONRP_MAC_IE_RES_ALLOC:
		return mac_dec_res_alloc(r, &v->res_alloc);
	case ONRP_MAC_IE_RACH:
		return mac_dec_rach(r, &v->rach);
	case ONRP_MAC_IE_RD_CAP:
		return mac_dec_rd_cap(r, &v->rd_cap);
	case ONRP_MAC_IE_ACCESS_TOKEN:
		return mac_dec_access_token(r, &v->access_token);
	case ONRP_MAC_IE_JOINING_INFO:
		return mac_dec_joining_info(r, &v->joining_info);
	case ONRP_MAC_IE_ESCAPE:
		return mac_dec_escape(r, v);
	case ONRP_MAC_IE_SHORT1_ESCAPE:
		return mac_dec_time_corr(r, true, &v->time_corr);
	case ONRP_MAC_IE_RD_STATUS:
		return mac_dec_rd_status(r, &v->rd_status);
	case ONRP_MAC_IE_RD_CAP_SHORT:
		return mac_dec_rd_cap_short(r, &v->rd_cap_short);
	case ONRP_MAC_IE_ASSOC_CTRL:
		return mac_dec_assoc_ctrl(r, &v->assoc_ctrl);
	case ONRP_MAC_IE_CONFIG_REQ:
	case ONRP_MAC_IE_KEEP_ALIVE:
	case ONRP_MAC_IE_SEC_INFO_SHORT:
		return 0;
	default:
		return -ENOTSUP;
	}
}

int onrp_mac_ie_payload_decode(uint8_t type, const uint8_t *buf, size_t len,
				struct onrp_mac_ie_val *v)
{
	struct mac_rd r = {buf, len, 0};
	int err;

	memset(v, 0, sizeof(*v));
	v->type = type;
	err = ie_decode(type, &r, v);
	if (err == -ENOTSUP) {
		return err;
	}
	/* Truncation first: values read past the end are meaningless. */
	if (rd_short(&r)) {
		return -EMSGSIZE;
	}
	return err ? err : (int)r.n;
}

/* ---- Builder --------------------------------------------------------------------- */

int onrp_mac_pdu_begin(struct onrp_mac_pdu_builder *b, uint8_t *buf, size_t cap,
			const struct onrp_mac_hdr *h)
{
	int n;

	if (b == NULL || buf == NULL || h == NULL) {
		return -EINVAL;
	}
	n = onrp_mac_hdr_encode(h, buf, cap);
	if (n < 0) {
		return n;
	}
	b->buf = buf;
	b->cap = cap;
	b->len = (size_t)n;
	return 0;
}

/* Mux header for plen octets: short types MAC_Ext 11, the others the
 * smallest length field (impl.: never MAC_Ext 00). */
static void mux_for(uint8_t type, size_t plen, struct onrp_mac_mux *m)
{
	memset(m, 0, sizeof(*m));
	m->type = type;
	m->len = (uint16_t)plen;
	if (type >= 0x40) {
		m->mac_ext = 3;
	} else {
		m->mac_ext = plen <= 0xFFU ? 1 : 2;
	}
}

/* Room for a mux header + plen octets; returns the header length. */
static int reserve(struct onrp_mac_pdu_builder *b, uint8_t type, size_t plen,
		   struct onrp_mac_mux *m)
{
	int hlen;

	mux_for(type, plen, m);
	hlen = onrp_mac_mux_encode(m, NULL, 0);
	if (hlen < 0) {
		return hlen;
	}
	if (b->cap - b->len < (size_t)hlen + plen) {
		return -ENOBUFS;
	}
	return onrp_mac_mux_encode(m, b->buf + b->len, (size_t)hlen);
}

int onrp_mac_pdu_add(struct onrp_mac_pdu_builder *b, const struct onrp_mac_ie_val *v)
{
	struct onrp_mac_mux m;
	int plen, hlen;

	if (b == NULL || v == NULL) {
		return -EINVAL;
	}
	plen = onrp_mac_ie_payload_encode(v, NULL, 0);
	if (plen < 0) {
		return plen;
	}
	hlen = reserve(b, v->type, (size_t)plen, &m);
	if (hlen < 0) {
		return hlen;
	}
	(void)onrp_mac_ie_payload_encode(v, b->buf + b->len + hlen, (size_t)plen);
	b->len += (size_t)hlen + (size_t)plen;
	return 0;
}

int onrp_mac_pdu_add_sdu(struct onrp_mac_pdu_builder *b, uint8_t type,
			  const uint8_t *data, size_t len)
{
	struct onrp_mac_mux m;
	int hlen;

	if (b == NULL || (data == NULL && len != 0) || len > 0xFFFFU || type >= 0x40 ||
	    type == ONRP_MAC_IE_TYPE_EXT) {
		return -EINVAL;
	}
	hlen = reserve(b, type, len, &m);
	if (hlen < 0) {
		return hlen;
	}
	if (len != 0) {
		memcpy(b->buf + b->len + hlen, data, len);
	}
	b->len += (size_t)hlen + len;
	return 0;
}

#define SDU_HDR_LONG 3U /* type octet, 16-bit length */

uint8_t *onrp_mac_pdu_sdu_room(struct onrp_mac_pdu_builder *b, size_t *cap)
{
	if (b == NULL || cap == NULL || b->cap - b->len <= SDU_HDR_LONG) {
		if (cap != NULL) {
			*cap = 0;
		}
		return NULL;
	}
	*cap = b->cap - b->len - SDU_HDR_LONG;
	return b->buf + b->len + SDU_HDR_LONG;
}

int onrp_mac_pdu_sdu_commit(struct onrp_mac_pdu_builder *b, uint8_t type, size_t len)
{
	const struct onrp_mac_mux m = {.type = type, .mac_ext = 2, .len = (uint16_t)len};

	if (b == NULL || type >= 0x40 || type == ONRP_MAC_IE_TYPE_EXT || len > 0xFFFFU ||
	    b->cap - b->len < SDU_HDR_LONG + len ||
	    onrp_mac_mux_encode(&m, b->buf + b->len, SDU_HDR_LONG) != (int)SDU_HDR_LONG) {
		return -EINVAL;
	}
	b->len += SDU_HDR_LONG + len;
	return 0;
}

int onrp_mac_pdu_add_padding(struct onrp_mac_pdu_builder *b, size_t n)
{
	int len;

	if (b == NULL) {
		return -EINVAL;
	}
	if (n == 0) {
		return 0;
	}
	if (b->cap - b->len < n) {
		return -ENOBUFS;
	}
	len = onrp_mac_padding_encode(n, b->buf + b->len, b->cap - b->len);
	if (len < 0) {
		return len;
	}
	b->len += (size_t)len;
	return 0;
}

/* ---- Parser ---------------------------------------------------------------------- */

int onrp_mac_pdu_parse(const uint8_t *pdu, size_t len, struct onrp_mac_hdr *h,
			struct onrp_mac_ie_iter *it)
{
	int n;

	if (pdu == NULL || h == NULL || it == NULL) {
		return -EINVAL;
	}
	n = onrp_mac_hdr_decode(pdu, len, h);
	if (n < 0) {
		return n;
	}
	onrp_mac_ie_iter_init(it, pdu, len, (size_t)n);
	return n;
}

int onrp_mac_ie_parse(const struct onrp_mac_ie *ie, struct onrp_mac_ie_val *v)
{
	int n;

	if (ie == NULL || v == NULL) {
		return -EINVAL;
	}
	n = onrp_mac_ie_payload_decode(ie->type, ie->payload, ie->len, v);
	return n < 0 ? n : 0;
}
