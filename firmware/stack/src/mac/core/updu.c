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
	 * (6.3.3.3; association signalling starts the link, impl.). To
	 * everyone: the RD Broadcasting header (6.3.3.4), the IV's receiver
	 * the broadcast address (5.9.1.3, Table 4.2.3.2-1). */
	const struct onrp_mac_hdr h = {
		.sec = sec ? ONRP_MAC_SEC_WITH_IE : ONRP_MAC_SEC_NONE,
		.type = rx_long == ONRP_MAC_LONG_ID_BROADCAST ? ONRP_MAC_HDR_RD_BROADCAST
							      : ONRP_MAC_HDR_UNICAST,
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

	int ss = mac_tb_fill(b, mac_sig_mcs(mac), mic); /* association: signalling (4.6) */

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
	case ONRP_MAC_IE_SOURCE_ROUTING:
		u->has_sr = true;
		u->sr = v->sr;
		break;
	case ONRP_MAC_IE_ACCESS_TOKEN:
		u->has_token = true;
		u->token = v->access_token.nonce;
		break;
	case ONRP_MAC_IE_ESCAPE:
		if (v->prop == ONRP_MAC_PROP_AIRTIME) {
			u->has_airtime = true;
			u->airtime = v->airtime;
		} else if (v->prop == ONRP_MAC_PROP_ASK) {
			u->has_ask = true;
			u->ask = v->ask;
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
		.tx_id = sp.hdr.tx_addr, .rx_id = u->hdr.rx_addr, .hpc = sp.info.hpc, .psn = sp.hdr.sn,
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

static int open_pdu(const struct onrp_mac *mac, const uint8_t *pdu, size_t len, struct mac_updu *u,
		    bool bcast)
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
	if (onrp_mac_hdr_decode(u->buf, len, &u->hdr) < 0) {
		return -ENOMSG;
	}
	if (bcast && u->hdr.type == ONRP_MAC_HDR_RD_BROADCAST) {
		u->hdr.rx_addr = ONRP_MAC_LONG_ID_BROADCAST; /* the IV's (5.9.1.3) */
	} else if (bcast || u->hdr.type != ONRP_MAC_HDR_UNICAST ||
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

int mac_updu_open(const struct onrp_mac *mac, const uint8_t *pdu, size_t len, struct mac_updu *u)
{
	return open_pdu(mac, pdu, len, u, false);
}

int mac_bpdu_open(const struct onrp_mac *mac, const uint8_t *pdu, size_t len, struct mac_updu *u)
{
	return open_pdu(mac, pdu, len, u, true);
}

/* Table 6.4.3.5-1 codes of the radio's values. */
