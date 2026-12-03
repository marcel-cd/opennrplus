// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Data PDUs on the allocation (4.2f; TS 103 636-4 5.6, 6.3, 5.9.1, S1):
 *
 *   header      DATA MAC PDU header (6.3.3.1), MAC security 01: the link
 *               HPC, PSN = SN, IV with the link's Long RD IDs (5.9.1.3);
 *               or, until the link HPC is set up and to (re)set it, the
 *               Unicast header (6.3.3.3: "shall" for MAC security
 *               resync), MAC security 10, Security Info IE with One time
 *               HPC / Resynchronizing HPC / One time HPC with HPC request
 *   message     Association Release (6.4.2.6) when released on the
 *               allocation (5.8.6), with the Unicast header
 *   MAC IEs     the tagged time correction (T2, proprietary, 6.3.4),
 *               Keep alive IE (6.4.3.14)
 *   SDU         user plane data flow 1 (Table 6.3.4-2), after the IEs
 *               (5.6 fill order)
 *   Padding IE  up to the TBS of the whole part (tb.c), then the MIC
 * The Reset bit is 0 (no reordering, impl.). Receiving: the HPC of the
 * Security Info IE (fresh against the link's counter, onrp_sec_rx_check)
 * or of the link's counter (onrp_sec_rx_hpc); the caller accepts.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "data_priv.h"

#define SEC_IE_LEN 7U /* mux header (MAC_Ext 01) + 5 (6.4.3.1) */
#define T2_IE_LEN  7U /* mux header + sub-type + tag + int16 (onrp/mac/ie.h) */
#define SDU_HDR    2U /* MAC_Ext 01 + length: SDUs up to 255 octets */

static const uint8_t iv_of[] = {
	[MAC_DH_ONE_TIME] = ONRP_MAC_IV_ONE_TIME_HPC,
	[MAC_DH_RESYNC] = ONRP_MAC_IV_RESYNC_HPC,
	[MAC_DH_HPC_REQ] = ONRP_MAC_IV_ONE_TIME_HPC_REQ,
};

int mac_dpdu_room(const struct onrp_mac *mac, uint8_t hdr, bool t2, uint8_t subslots)
{
	bool sec = mac_sec_on(mac);
	bool uni = sec && hdr != MAC_DH_DATA;
	int n = onrp_phy_tbs_bytes(mac->par.mcs, subslots);

	n -= uni ? (int)(ONRP_MAC_HDR_LEN_UNICAST + SEC_IE_LEN) : (int)ONRP_MAC_HDR_LEN_DATA;
	n -= (t2 ? (int)T2_IE_LEN : 0) + (int)SDU_HDR + (sec ? (int)ONRP_SEC_MIC_LEN : 0);
	return ONRP_CLAMP(n, 0, (int)ONRP_MAC_SDU_MAX);
}

static int content(struct onrp_mac_pdu_builder *b, const struct mac_dpdu_tx *in, bool uni,
		   uint32_t hpc, uint8_t kidx)
{
	int err = 0;

	if (uni) {
		const struct onrp_mac_ie_val v = {
			.type = ONRP_MAC_IE_SEC_INFO,
			.sec_info = {.key_index = kidx, .iv_type = iv_of[in->hdr], .hpc = hpc},
		};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->release) {
		/* 5.6: MAC messages first. */
		const struct onrp_mac_ie_val v = {
			.type = ONRP_MAC_IE_ASSOC_RELEASE, .assoc_rel = {.cause = in->rel_cause},
		};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->t2) {
		err = onrp_mac_pdu_add_time_corr_ref(b, in->t2_sn, in->t2_rv, in->t2_ticks);
	}
	if (err == 0 && in->route != 0) {
		struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_ROUTE};

		if (in->route_ch != NULL) {
			v.route = *in->route_ch;
		}
		v.route.route = in->route == 1U;
		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->keepalive) {
		const struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_KEEP_ALIVE};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->sdu_len != 0) {
		err = onrp_mac_pdu_add_sdu(b, ONRP_MAC_IE_UP_FLOW1, in->sdu, in->sdu_len);
	}
	return err;
}

int mac_dpdu_build(const struct onrp_mac *mac, struct onrp_sec_tx_ctr *tx,
		   const struct mac_dpdu_tx *in, uint8_t *buf, size_t cap, uint16_t *sn,
		   uint32_t *hpc)
{
	bool sec = mac_sec_on(mac) && !in->plain;
	bool uni = sec && in->hdr != MAC_DH_DATA;
	size_t mic = sec ? ONRP_SEC_MIC_LEN : 0U;
	struct onrp_mac_pdu_builder b;
	uint16_t s;
	uint32_t h;

	if (cap < mic || in->hdr >= ONRP_ARRAY_SIZE(iv_of)) {
		return -EINVAL;
	}
	onrp_sec_tx_next(tx, &s, &h);

	const struct onrp_mac_hdr hd = {
		.sec = !sec ? ONRP_MAC_SEC_NONE : uni ? ONRP_MAC_SEC_WITH_IE : ONRP_MAC_SEC_NO_IE,
		.type = uni ? ONRP_MAC_HDR_UNICAST : ONRP_MAC_HDR_DATA,
		.sn = s,
		.rx_addr = in->peer,
		.tx_addr = mac->long_id,
	};
	int err = onrp_mac_pdu_begin(&b, buf, cap - mic, &hd);

	if (err == 0) {
		uint8_t kidx;

		(void)mac_keys_seal_pref(mac, in->key_pref, &kidx);
		err = content(&b, in, uni, h, kidx);
	}
	if (err == 0) {
		err = mac_tb_fill_to(&b, mac->par.mcs, mic, in->subslots);
	}
	if (err < 0) {
		return err == -ENOBUFS ? -EMSGSIZE : err;
	}
	*sn = s;
	*hpc = h;
	if (!sec) {
		return (int)onrp_mac_pdu_len(&b);
	}

	struct onrp_sec_iv iv;

	/* 5.9.1.3: the link's Long RD IDs (a DATA header carries none). */
	(void)onrp_sec_iv_from_hdr(&hd, h, mac->long_id, in->peer, &iv);
	return onrp_sec_seal(mac_keys_seal_pref(mac, in->key_pref, NULL), &iv, buf,
			     onrp_mac_pdu_len(&b), cap);
}

/* Decipher and check the MIC against the link's counter. */
static int open_sec(const struct onrp_mac *mac, const struct onrp_sec_rx_ctr *rx, uint32_t peer,
		    struct mac_dpdu_rx *d, size_t len, size_t *plain)
{
	struct onrp_sec_pdu sp;
	struct onrp_sec_iv iv;
	uint32_t hpc;
	int err;

	if (!mac_keys_ready(mac)) {
		return -EACCES;
	}
	if (onrp_sec_pdu_inspect(d->buf, len, &sp) != 0) {
		return -ENOMSG;
	}
	if (sp.sec_ie_hpc) {
		/* Its own HPC: only one we have not seen (replay, S1). */
		if (onrp_sec_rx_check(rx, sp.info.hpc, sp.hdr.sn) != 0) {
			return -EALREADY;
		}
		hpc = sp.info.hpc;
		d->has_iv = true;
		d->iv_type = sp.info.iv_type;
	} else {
		err = onrp_sec_rx_hpc(rx, sp.hdr.sn, &hpc);
		if (err) {
			return err; /* -ENOENT: no link HPC; -EALREADY: replay */
		}
	}
	(void)onrp_sec_iv_from_hdr(&sp.hdr, hpc, peer, mac->long_id, &iv);

	/* By the Key Index its IE names, else both pairs (K2). */
	int n = mac_keys_open(mac, sp.sec_ie_hpc, sp.info.key_index, &iv, d->buf, len,
			      &d->key_index);

	if (n < 0) {
		return n == -EMSGSIZE ? -ENOMSG : -EBADMSG;
	}
	d->secured = true;
	d->hpc = hpc;
	*plain = (size_t)n;
	return 0;
}

static void take(struct mac_dpdu_rx *d, const struct onrp_mac_ie *ie)
{
	struct onrp_mac_ie_val v;

	switch (ie->type) {
	case ONRP_MAC_IE_UP_FLOW1:
		if (d->sdu == NULL) {
			d->sdu = ie->payload;
			d->sdu_len = ie->len;
		}
		break;
	case ONRP_MAC_IE_KEEP_ALIVE:
		d->keepalive = true;
		break;
	case ONRP_MAC_IE_ESCAPE:
		/* cl. 6.4.1: an incorrect IE is not acted on. */
		if (onrp_mac_ie_parse(ie, &v) == 0 && v.prop == 0 && v.time_corr.has_ref) {
			d->has_t2 = true;
			d->t2 = v.time_corr;
		} else if (onrp_mac_ie_parse(ie, &v) == 0 && v.prop == ONRP_MAC_PROP_ROUTE) {
			d->has_route = true;
			d->route = v.route.route;
			d->route_ie = v.route;
		}
		break;
	case ONRP_MAC_IE_ASSOC_RELEASE:
		if (onrp_mac_ie_parse(ie, &v) == 0) {
			d->has_rel = true;
			d->rel_cause = v.assoc_rel.cause;
		}
		break;
	default:
		break; /* the Security Info IE was taken by the inspection */
	}
}

int mac_dpdu_open(const struct onrp_mac *mac, const struct onrp_sec_rx_ctr *rx, uint32_t peer,
		  bool plain_ok, const uint8_t *pdu, size_t len, struct mac_dpdu_rx *d)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	size_t plain = len;

	memset(d, 0, offsetof(struct mac_dpdu_rx, buf));
	if (len > sizeof(d->buf)) {
		return -ENOMSG;
	}
	memcpy(d->buf, pdu, len);
	if (onrp_mac_hdr_decode(d->buf, len, &d->hdr) < 0) {
		return -ENOMSG;
	}
	if (d->hdr.type == ONRP_MAC_HDR_UNICAST) {
		if (d->hdr.rx_addr != mac->long_id || d->hdr.tx_addr != peer) {
			return -ENOMSG;
		}
	} else if (d->hdr.type != ONRP_MAC_HDR_DATA) {
		return -ENOMSG;
	}
	if (d->hdr.sec == ONRP_MAC_SEC_NONE) {
		if (!plain_ok) {
			return -EACCES; /* S1: not acted on */
		}
	} else if (plain_ok && mac_sec_on(mac)) {
		return -EACCES; /* a pledge has no keys: not its PDU (4.3b) */
	} else {
		int err = open_sec(mac, rx, peer, d, len, &plain);

		if (err) {
			return err;
		}
	}
	if (onrp_mac_pdu_parse(d->buf, plain, &d->hdr, &it) < 0) {
		return -ENOMSG;
	}
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		take(d, &ie);
	}
	return 0;
}

bool mac_harq_dup(const struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, int err,
		  const struct mac_dpdu_rx *d)
{
	uint8_t p = h->harq.process & 7U;
	uint8_t bit = (uint8_t)(1U << p);

	if (h->format != ONRP_PHY_FMT_HARQ || (s->valid & bit) == 0 ||
	    ((s->ndi & bit) != 0) != (h->harq.ndi != 0)) {
		return false;
	}
	return err == -EALREADY || (err == 0 && !d->secured && d->hdr.sn == s->sn[p]);
}

void mac_harq_took(struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, uint16_t sn)
{
	uint8_t p = h->harq.process & 7U;
	uint8_t bit = (uint8_t)(1U << p);

	if (h->format == ONRP_PHY_FMT_HARQ) {
		s->ndi = (uint8_t)((s->ndi & ~bit) | (h->harq.ndi ? bit : 0U));
		s->valid |= bit;
		s->sn[p] = sn;
	}
}
