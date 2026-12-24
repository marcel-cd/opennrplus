// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC PDU (TS 103 636-4 cl. 6.3.1): any message / IE as a tagged value,
 * its payload coders, the PDU builder (TX) and parser (RX).
 * Conventions: onrp/mac.h.
 */

#ifndef ONRP_MAC_PDU_H_
#define ONRP_MAC_PDU_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/hdr.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/msg.h>
#include <onrp/mac/mux.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Any message or IE; type selects the member. Types without a member
 * (Keep alive, Configuration Request, Security Info short form) have no
 * payload. ONRP_MAC_IE_ESCAPE: prop names the OpenNR+ IE — 0 the time
 * correction (time_corr, as ONRP_MAC_IE_SHORT1_ESCAPE), or
 * ONRP_MAC_PROP_AIRTIME (airtime); both reconfiguration messages use
 * reconfig. */
struct onrp_mac_ie_val {
	uint8_t type; /* enum onrp_mac_ie_type */
	uint8_t prop; /* ONRP_MAC_IE_ESCAPE: 0, ONRP_MAC_PROP_AIRTIME, _ROUTE or _ASK */
	union {
		struct onrp_mac_network_beacon nb;
		struct onrp_mac_cluster_beacon cb;
		struct onrp_mac_assoc_req assoc_req;
		struct onrp_mac_assoc_resp assoc_resp;
		struct onrp_mac_assoc_release assoc_rel;
		struct onrp_mac_reconfig reconfig;
		struct onrp_mac_sec_info sec_info;
		struct onrp_mac_route_info route_info;
		struct onrp_mac_load_info load_info;
		struct onrp_mac_source_routing sr;
		struct onrp_mac_res_alloc res_alloc;
		struct onrp_mac_rach rach;
		struct onrp_mac_rd_cap rd_cap;
		struct onrp_mac_access_token access_token;
		struct onrp_mac_joining_info joining_info;
		struct onrp_mac_rd_status rd_status;
		struct onrp_mac_rd_cap_short rd_cap_short;
		struct onrp_mac_assoc_ctrl assoc_ctrl;
		struct onrp_mac_time_corr time_corr;
		struct onrp_mac_airtime_ie airtime;
		struct onrp_mac_route_ie route;
		struct onrp_mac_ask_ie ask;
	};
};

/* Payload (without mux header) of v. buf == NULL: length only. */
int onrp_mac_ie_payload_encode(const struct onrp_mac_ie_val *v, uint8_t *buf, size_t cap);
/* Decode a payload of the given type into v (v->type set). Returns the
 * octets the content occupies (≤ len). Extra octets are ignored (impl.:
 * room for fields a later release adds behind reserved flags). */
int onrp_mac_ie_payload_decode(uint8_t type, const uint8_t *buf, size_t len,
				struct onrp_mac_ie_val *v);

/* ---- Builder (TX) ------------------------------------------------------------ */

struct onrp_mac_pdu_builder {
	uint8_t *buf;
	size_t cap;
	size_t len;
};

/* Start a PDU: MAC Header Type + common header. */
int onrp_mac_pdu_begin(struct onrp_mac_pdu_builder *b, uint8_t *buf, size_t cap,
			const struct onrp_mac_hdr *h);
/* Append a message / IE with its mux header: short types MAC_Ext 11,
 * the others MAC_Ext 01 (≤ 255 octets) or 10, never 00 (impl., digest
 * 2.3: the spec does not say which IEs may omit the length). On error
 * the PDU is unchanged. */
int onrp_mac_pdu_add(struct onrp_mac_pdu_builder *b, const struct onrp_mac_ie_val *v);
/* Append a raw payload: MAC SDU of a flow, or any other non-short type. */
int onrp_mac_pdu_add_sdu(struct onrp_mac_pdu_builder *b, uint8_t type,
			  const uint8_t *data, size_t len);
/* A raw payload written in place: where it goes and its room (*cap) with
 * a 16-bit length (MAC_Ext 10, 6.3.4 option e), NULL if none; then its
 * length and type, which append it (the update's long SDUs). */
uint8_t *onrp_mac_pdu_sdu_room(struct onrp_mac_pdu_builder *b, size_t *cap);
int onrp_mac_pdu_sdu_commit(struct onrp_mac_pdu_builder *b, uint8_t type, size_t len);
/* Time correction (T2): short form if it fits an int8, else normal. */
int onrp_mac_pdu_add_time_corr(struct onrp_mac_pdu_builder *b, int32_t ticks);
/* Tagged time correction (T2): measured on the uplink with MAC sequence
 * number sn and redundancy version rv; joining: enum onrp_mac_joining;
 * ticks clamped to int16. */
int onrp_mac_pdu_add_time_corr_ref(struct onrp_mac_pdu_builder *b, uint16_t sn, uint8_t rv,
				    uint8_t joining, int32_t ticks);
/* Padding IE of n octets in total (cl. 6.4.3.8); goes last. */
int onrp_mac_pdu_add_padding(struct onrp_mac_pdu_builder *b, size_t n);

static inline size_t onrp_mac_pdu_len(const struct onrp_mac_pdu_builder *b)
{
	return b->len;
}

/* ---- Parser (RX) ------------------------------------------------------------- */

/* Decode header + common header and set up the IE iterator. len must
 * exclude the MIC: a secured PDU goes through onrp_sec_open() first.
 * Returns the header length. */
int onrp_mac_pdu_parse(const uint8_t *pdu, size_t len, struct onrp_mac_hdr *h,
			struct onrp_mac_ie_iter *it);
/* Decode a received IE into v. 0, or -ENOTSUP (no decoder: use
 * ie->payload), -EBADMSG, -EMSGSIZE. */
int onrp_mac_ie_parse(const struct onrp_mac_ie *ie, struct onrp_mac_ie_val *v);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_PDU_H_ */
