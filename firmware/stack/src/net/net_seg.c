// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CVG service type 2 (TS 103 636-5 6.2.2.4), transmission and
 * segmentation (6.2.7) into complete DLC SDUs of service type 2
 * (5.2.3.1); the other direction: net_reasm.c.
 *
 *   SI 00  the SDU fits the PDU: complete
 *   SI 01  the first segment (its offset is 0, not sent)
 *   SI 11  a middle segment, with the Segmentation offset
 *   SI 10  the last segment, with the Segmentation offset
 * Every segment of an SDU carries its CVG sequence number and is a DLC
 * SDU of its own, with its own routing header: a router forwards it as
 * it is.
 */

#include <errno.h>
#include <string.h>

#include <onrp/util.h>

#include "net_priv.h"

int onrp_net_pdu_build(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t cvg_sn,
		       uint16_t dlc_sn, uint32_t delay_us, const uint8_t *sdu, size_t len,
		       size_t off, size_t mac_max, uint8_t *out, size_t cap, size_t *taken)
{
	struct onrp_dlc_route r;
	size_t rest, fit, k, h;
	uint8_t si;
	int err, b, c;

	if (n == NULL || out == NULL || taken == NULL || (sdu == NULL && len != 0) ||
	    off > len || (off == len && len != 0) || len > ONRP_NET_SDU_MAX) {
		return -EINVAL;
	}
	if (!net_ep_tx(n, ep)) {
		return -ENOENT;
	}
	err = net_route_for(n, dst, ep, &r);
	if (err) {
		return err;
	}
	r.delay_us = delay_us;
	r.seq = (uint8_t)dlc_sn; /* routing type 101: the DLC's sequence number (5.3.4) */
	h = ONRP_DLC_HDR1_LEN + (size_t)onrp_dlc_route_len(&r);
	if (mac_max > cap) {
		mac_max = cap; /* the buffer is the limit then */
	}
	if (mac_max <= h) {
		return -EMSGSIZE;
	}
	rest = len - off;
	fit = onrp_cvg_data_ep_room(mac_max - h, off != 0);
	if (off == 0) {
		si = rest <= fit ? ONRP_CVG_SI_COMPLETE : ONRP_CVG_SI_FIRST;
	} else {
		si = rest <= fit ? ONRP_CVG_SI_LAST : ONRP_CVG_SI_MIDDLE;
	}
	k = rest <= fit ? rest : fit;
	if (k == 0 && rest != 0) {
		return -EMSGSIZE;
	}
	/* 5.2.3.1: service type 2, SI 00, the DLC SDU complete; 5.3.1: the
	 * routing header at its beginning, the CVG PDU after it (5.3.4). */
	(void)onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, dlc_sn, 0, out, cap);
	b = onrp_dlc_route_encode(&r, &out[ONRP_DLC_HDR1_LEN], cap - ONRP_DLC_HDR1_LEN);
	if (b < 0) {
		return b;
	}
	c = onrp_cvg_data_ep_encode(ep, si, cvg_sn & ONRP_CVG_SN_MASK,
				    off != 0 ? (uint16_t)off : 0U, sdu != NULL ? &sdu[off] : NULL,
				    k, &out[h], cap - h);
	if (c < 0) {
		return c;
	}
	*taken = k;
	return (int)h + c;
}

int net_pdu_build_raw(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t dlc_sn,
		      uint32_t delay_us, const uint8_t *cvg, size_t len, size_t mac_max,
		      uint8_t *out, size_t cap)
{
	struct onrp_dlc_route r;
	size_t h;
	int err = net_route_for(n, dst, ep, &r);
	int b;

	if (err) {
		return err;
	}
	r.delay_us = delay_us;
	r.seq = (uint8_t)dlc_sn;
	h = ONRP_DLC_HDR1_LEN + (size_t)onrp_dlc_route_len(&r);
	if (h + len > ONRP_MIN(mac_max, cap)) {
		return -EMSGSIZE; /* signalling is not segmented */
	}
	(void)onrp_dlc_hdr1_encode(true, ONRP_DLC_SI_COMPLETE, dlc_sn, 0, out, cap);
	b = onrp_dlc_route_encode(&r, &out[ONRP_DLC_HDR1_LEN], cap - ONRP_DLC_HDR1_LEN);
	if (b < 0) {
		return b;
	}
	memcpy(&out[h], cvg, len);
	return (int)(h + len);
}
