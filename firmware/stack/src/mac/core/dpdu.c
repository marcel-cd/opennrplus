// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Data PDUs on the allocation (TS 103 636-4 5.6, 6.3, 5.9.1, S1):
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
 *               the OpenNR+ route IE (FT) and "route for me" IE (PT),
 *               Keep alive IE (6.4.3.14)
 *   SDU         user plane data flow 1 (Table 6.3.4-2), after the IEs
 *               (5.6 fill order)
 *   Padding IE  up to the TBS of the whole part (tb.c), then the MIC
 * The Reset bit is 0 (no reordering, impl.). Receiving: dpdu_open.c.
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

int mac_dpdu_room(const struct onrp_mac *mac, uint8_t mcs, uint8_t hdr, bool t2, uint8_t subslots)
{
	bool sec = mac_sec_on(mac);
	bool uni = sec && hdr != MAC_DH_DATA;
	int n = onrp_phy_tbs_bytes(mcs, subslots);

	n -= uni ? (int)(ONRP_MAC_HDR_LEN_UNICAST + SEC_IE_LEN) : (int)ONRP_MAC_HDR_LEN_DATA;
	n -= (t2 ? (int)T2_IE_LEN : 0) + (int)SDU_HDR + (sec ? (int)ONRP_SEC_MIC_LEN : 0);
	return ONRP_CLAMP(n, 0, (int)ONRP_MAC_SDU_MAX);
}

int mac_dpdu_room_long(const struct onrp_mac *mac, uint8_t mcs, uint8_t hdr, bool t2,
		       uint8_t subslots)
{
	int n = onrp_phy_tbs_bytes(mcs, subslots);
	bool sec = mac_sec_on(mac);
	bool uni = sec && hdr != MAC_DH_DATA;

	n -= uni ? (int)(ONRP_MAC_HDR_LEN_UNICAST + SEC_IE_LEN) : (int)ONRP_MAC_HDR_LEN_DATA;
	n -= (t2 ? (int)T2_IE_LEN : 0) + (int)SDU_HDR + 1 + (sec ? (int)ONRP_SEC_MIC_LEN : 0);
	return n > 0 ? n : 0;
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
		err = onrp_mac_pdu_add_time_corr_ref(b, in->t2_sn, in->t2_rv, in->joining,
						     in->t2_ticks);
	}
	if (err == 0 && in->route != 0) {
		struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_ROUTE};

		if (in->route_ch != NULL) {
			v.route = *in->route_ch;
		}
		v.route.route = in->route == 1U;
		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->ask != NULL) {
		const struct onrp_mac_ie_val v = {
			.type = ONRP_MAC_IE_ESCAPE, .prop = ONRP_MAC_PROP_ASK, .ask = *in->ask,
		};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->alloc != NULL) {
		err = onrp_mac_pdu_add(b, in->alloc);
	}
	if (err == 0 && in->cb != NULL) {
		err = onrp_mac_pdu_add(b, in->cb);
		if (err == 0 && in->cb_rach != NULL) {
			err = onrp_mac_pdu_add(b, in->cb_rach);
		}
	}
	if (err == 0 && in->route_info != NULL) {
		const struct onrp_mac_ie_val v = {
			.type = ONRP_MAC_IE_ROUTE_INFO, .route_info = *in->route_info,
		};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->mem_full) {
		/* -4 6.4.3.13: memory full, for how long unknown (11). */
		const struct onrp_mac_ie_val v = {
			.type = ONRP_MAC_IE_RD_STATUS,
			.rd_status = {.status = ONRP_MAC_RD_STATUS_MEMORY_FULL, .duration = 11},
		};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->keepalive) {
		const struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_KEEP_ALIVE};

		err = onrp_mac_pdu_add(b, &v);
	}
	if (err == 0 && in->sdu_len != 0) {
		err = onrp_mac_pdu_add_sdu(b, ONRP_MAC_IE_UP_FLOW1, in->sdu, in->sdu_len);
	}
	if (err == 0 && in->fill != NULL) {
		size_t cap;
		uint8_t *dst = onrp_mac_pdu_sdu_room(b, &cap);
		int n = dst != NULL ? in->fill(in->fill_ctx, dst, ONRP_MIN(cap, in->fill_max)) : 0;

		err = n > 0 ? onrp_mac_pdu_sdu_commit(b, ONRP_MAC_IE_UP_FLOW1, (size_t)n) : -ENODATA;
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
	if (onrp_sec_tx_next(tx, &s, &h) != 0) {
		return -EOVERFLOW; /* the counter at its end: the link ends (S1, sec.h) */
	}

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
		err = mac_tb_fill_to(&b, in->mcs, mic, in->subslots);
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
