// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Unicast MAC PDUs of association signalling (TS 103 636-4 5.8.4 -
 * 5.8.6, CCCH with the Unicast header, 6.3.3.3), with MAC security mode
 * 1 (5.9.1, rule S1):
 *
 *   Unicast header       MAC security 10, Reset 1, SN of the link
 *   MAC Security Info    One time HPC (5.8.4 / 5.8.5), plain text; the
 *                        ciphered part starts right after it (sec.h)
 *   message + IEs        ciphered
 *   Padding IE           ciphered, fills the transport block (tb.c, 5.6,
 *                        6.4.3.8: "just before the MIC")
 *   MIC                  5 octets, ciphered: the block's last octets
 *
 * IV (Table 5.9.1.3-1): TX / RX Long RD ID of the header, the HPC of the
 * Security Info IE, PSN = SN. Every PDU's (HPC, SN) comes from the
 * link's TX counter, so an IV is never used twice (5.9.1.1). With
 * security.mode 0 the same PDUs go plain, padded the same way.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "assoc_priv.h"

bool mac_sec_on(const struct onrp_mac *mac)
{
	return mac->env->fixed.security == 1U && !mac->pledge;
}

bool mac_link_sec(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	return mac_sec_on(mac) && c->sec != ONRP_MAC_LINK_PLAIN;
}

int mac_updu_begin(const struct onrp_mac *mac, struct onrp_mac_pdu_builder *b, uint8_t *buf,
		   size_t cap, uint32_t rx_long, uint16_t sn, uint32_t hpc, bool sec)
{
	/* Reset 1: the receiver takes this PDU as the first of the link
	 * (6.3.3.3; association signalling starts the link, impl.). */
	const struct onrp_mac_hdr h = {
		.sec = sec ? ONRP_MAC_SEC_WITH_IE : ONRP_MAC_SEC_NONE,
		.type = ONRP_MAC_HDR_UNICAST,
		.reset = true,
		.sn = sn & ONRP_MAC_SN_MAX,
		.rx_addr = rx_long,
		.tx_addr = mac->long_id,
	};

	if (cap < ONRP_SEC_MIC_LEN) {
		return -ENOBUFS;
	}

	/* Room for the MIC stays free. */
	int err = onrp_mac_pdu_begin(b, buf, sec ? cap - ONRP_SEC_MIC_LEN : cap, &h);

	if (err == 0 && sec) {
		uint8_t kidx;

		(void)mac_keys_seal(mac, &kidx);

		const struct onrp_mac_ie_val v = {
			.type = ONRP_MAC_IE_SEC_INFO,
			.sec_info = {.version = 0, .key_index = kidx,
				     .iv_type = ONRP_MAC_IV_ONE_TIME_HPC, .hpc = hpc},
		};

		err = onrp_mac_pdu_add(b, &v);
	}
	return err;
}

int mac_updu_end(const struct onrp_mac *mac, struct onrp_mac_pdu_builder *b, uint32_t rx_long,
		 uint16_t sn, uint32_t hpc, bool sec)
{
	size_t mic = sec ? ONRP_SEC_MIC_LEN : 0U;

	/* The slot planning (ft_assoc.c, pt_ra_plan.c) counts with at most
	 * ONRP_MAC_PDU_MAX octets before padding. */
	if (onrp_mac_pdu_len(b) + mic > ONRP_MAC_PDU_MAX) {
		return -EMSGSIZE;
	}

	int ss = mac_tb_fill(b, mac->par.mcs, mic);

	if (ss < 0 || !sec) {
		return ss < 0 ? ss : (int)onrp_mac_pdu_len(b);
	}

	const struct onrp_sec_iv iv = {
		.tx_id = mac->long_id, .rx_id = rx_long, .hpc = hpc, .psn = sn & ONRP_MAC_SN_MAX,
	};

	return onrp_sec_seal(mac_keys_seal(mac, NULL), &iv, b->buf, onrp_mac_pdu_len(b),
			     b->cap + ONRP_SEC_MIC_LEN);
}

static void take(struct mac_updu *u, const struct onrp_mac_ie_val *v)
{
	switch (v->type) {
	case ONRP_MAC_IE_ASSOC_REQ:
		u->has_req = true;
		u->req = v->assoc_req;
		break;
	case ONRP_MAC_IE_ASSOC_RESP:
		u->has_resp = true;
		u->resp = v->assoc_resp;
		break;
	case ONRP_MAC_IE_ASSOC_RELEASE:
		u->has_rel = true;
		u->rel = v->assoc_rel;
		break;
	case ONRP_MAC_IE_RD_CAP:
		u->has_cap = true;
		u->cap = v->rd_cap;
		break;
	case ONRP_MAC_IE_ASSOC_CTRL:
		u->has_ctrl = true;
		u->ctrl = v->assoc_ctrl;
		break;
	case ONRP_MAC_IE_RES_ALLOC:
		u->has_alloc = true;
		u->alloc = v->res_alloc;
		break;
	case ONRP_MAC_IE_ACCESS_TOKEN:
		u->has_token = true;
		u->token = v->access_token.nonce;
		break;
	case ONRP_MAC_IE_ESCAPE:
		if (v->prop == ONRP_MAC_PROP_AIRTIME) {
			u->has_airtime = true;
			u->airtime = v->airtime;
		}
		break;
	default:
		break;
	}
}

/* Decipher and check the MIC (5.9.1.2, 5.9.1.3): the HPC from the
 * Security Info IE (association signalling: always present, S1). len is
 * the whole transport block as received: its last 5 octets are the MIC,
 * the Padding IE in front of it the parser skips. A sender that leaves
 * the radio's zero fill behind its MIC (no padding, against 5.6 /
 * 6.4.3.8) is not searched for (impl.: one CMAC per candidate end, and
 * every try is one more chance for a forged MIC to pass). */
static int open_sec(const struct onrp_mac *mac, struct mac_updu *u, size_t len, size_t *plain)
{
	struct onrp_sec_pdu sp;

	if (!mac_keys_ready(mac)) {
		return -EACCES;
	}
	if (onrp_sec_pdu_inspect(u->buf, len, &sp) != 0 || !sp.sec_ie_hpc) {
		return -ENOTSUP; /* PDUs on the link's HPC: 4.2f */
	}

	const struct onrp_sec_iv iv = {
		.tx_id = sp.hdr.tx_addr, .rx_id = sp.hdr.rx_addr, .hpc = sp.info.hpc, .psn = sp.hdr.sn,
	};
	/* The Key Index the IE names (K2). */
	uint8_t used;
	int n = mac_keys_open(mac, true, sp.info.key_index, &iv, u->buf, len, &used);

	if (n < 0) {
		return n == -EMSGSIZE ? n : -EBADMSG;
	}
	u->secured = true;
	u->hpc = sp.info.hpc;
	*plain = (size_t)n;
	return 0;
}

int mac_updu_open(const struct onrp_mac *mac, const uint8_t *pdu, size_t len, struct mac_updu *u)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;
	size_t plain = len;
	int ret = 0;

	memset(u, 0, sizeof(*u));
	if (len > sizeof(u->buf)) {
		return -EMSGSIZE;
	}
	memcpy(u->buf, pdu, len);
	if (onrp_mac_hdr_decode(u->buf, len, &u->hdr) < 0 || u->hdr.type != ONRP_MAC_HDR_UNICAST ||
	    u->hdr.rx_addr != mac->long_id) {
		return -ENOMSG;
	}
	if (u->hdr.sec == ONRP_MAC_SEC_NONE) {
		/* S1: plain signalling is not acted on; the content is
		 * still read, so the FT can say why (cause 3). A zero tail
		 * reads as padding to the end (mux.c, impl.). */
		ret = mac_sec_on(mac) ? -EACCES : 0;
	} else {
		int err = open_sec(mac, u, len, &plain);

		if (err) {
			return err;
		}
	}
	if (onrp_mac_pdu_parse(u->buf, plain, &u->hdr, &it) < 0) {
		return -EINVAL;
	}
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		/* cl. 6.4.1: an incorrect IE is not acted on. */
		if (onrp_mac_ie_parse(&ie, &v) == 0) {
			take(u, &v);
		}
	}
	return ret;
}

/* Table 6.4.3.5-1 codes of the radio's values. */
static uint8_t pow2_code(uint32_t n)
{
	return n >= 8U ? 3U : n >= 4U ? 2U : n >= 2U ? 1U : 0U;
}

static uint8_t soft_buffer_code(uint32_t bytes)
{
	static const uint32_t size[] = {16000, 25344, 32000, 64000, 128000,
					256000, 512000, 1024000, 2048000};
	uint8_t code = 0;

	for (uint8_t i = 0; i < ONRP_ARRAY_SIZE(size); i++) {
		if (bytes >= size[i]) {
			code = i;
		}
	}
	return code;
}

void mac_rd_cap_fill(const struct onrp_mac *mac, struct onrp_mac_ie_val *v)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	const struct onrp_phy_band *b = c->band_count > 0 ? &c->band[0] : NULL;
	int gain = b != NULL ? (b->rx_gain_db + 10) / 2 : 5;
	bool ft = mac->role == ONRP_MAC_ROLE_FT;

	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RD_CAP};
	/* A.2.0: Release 2 — the release of this MAC, not the modem's
	 * version number. No Group Assignment (R2), no paging; the FT
	 * (gateway, sink) runs the mesh beacons; scheduled access; DLC
	 * service type 2, the one the data service sends (TS 103 636-5
	 * B.1.2: one type alone is allowed; code 2, Table 6.4.3.5-1, as
	 * TS 103 874-2 7.3.4.3.5 sets it; 4.3c, doc/stack/dlc.md). */
	v->rd_cap.release = 2;
	v->rd_cap.op_modes = ft ? ONRP_MAC_OP_FT : ONRP_MAC_OP_PT;
	v->rd_cap.mesh = ft;
	v->rd_cap.scheduled = true;
	v->rd_cap.mac_security = mac_sec_on(mac) ? 1U : 0U;
	v->rd_cap.dlc_service = 2;
	/* The modem counts power classes from 1 (class II = "2",
	 * doc/stack/mac.md); the IE from 0 (6.4.3.5). */
	v->rd_cap.phy.power_class =
		(uint8_t)(b != NULL && b->power_class > 0 ? ONRP_MIN(b->power_class - 1U, 7U) : 0U);
	v->rd_cap.phy.max_nss_rx = pow2_code(c->spatial_streams);
	v->rd_cap.phy.rx_gain = (uint8_t)ONRP_CLAMP(gain, 0, 8);
	/* PT: at most its fixed MCS too (plan 4.10: what its buffers take). */
	uint8_t max_mcs = ft ? c->mcs_max : (uint8_t)ONRP_MIN(c->mcs_max, mac->env->fixed.mcs);

	v->rd_cap.phy.max_mcs = (uint8_t)ONRP_MIN(max_mcs, 11U);
	v->rd_cap.phy.soft_buffer = soft_buffer_code(c->harq_soft_buf);
	v->rd_cap.phy.harq_procs = pow2_code(c->harq_processes);
	v->rd_cap.phy.harq_fb_delay = (uint8_t)ONRP_MIN(onrp_phy_harq_delay(mac->env->phy), 6U);
}

int mac_release_build(const struct onrp_mac *mac, struct onrp_sec_tx_ctr *tx, uint32_t rx_long,
		      uint8_t cause, bool sec, uint8_t *buf, size_t cap)
{
	struct onrp_mac_pdu_builder b;
	uint16_t sn;
	uint32_t hpc;

	onrp_sec_tx_next(tx, &sn, &hpc);

	const struct onrp_mac_ie_val v = {
		.type = ONRP_MAC_IE_ASSOC_RELEASE, .assoc_rel = {.cause = cause},
	};
	int err = mac_updu_begin(mac, &b, buf, cap, rx_long, sn, hpc, sec);

	if (err == 0) {
		err = onrp_mac_pdu_add(&b, &v);
	}
	return err < 0 ? err : mac_updu_end(mac, &b, rx_long, sn, hpc, sec);
}

void mac_assoc_indicate(const struct onrp_mac *mac, const struct onrp_mac_assoc_ind *a)
{
	struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_ASSOC, .assoc = *a};

	ind.assoc.role = mac->role;
	if (mac->role == ONRP_MAC_ROLE_PT) {
		ind.assoc.pledge = mac->pledge;
	}
	mac_indicate(mac, &ind);
}
