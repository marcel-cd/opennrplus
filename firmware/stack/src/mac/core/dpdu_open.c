// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Data PDUs on the allocation, received (TS 103 636-4 5.9.1, S1;
 * built: dpdu.c): the HPC of the Security Info IE (this link's and
 * fresh, onrp_sec_link_check) or of the link's counter
 * (onrp_sec_rx_hpc); the caller accepts. Its IEs: the SDU (user plane
 * flow 1), Keep alive, the OpenNR+ IEs (T2, route, "route for me"), an
 * Association Release, RD Status ("memory full"), a Resource
 * Allocation (a move; Add 1 and DL: the broadcast window).
 * An RD Broadcast of the peer (the window's) opens the same way.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "data_priv.h"

/* Decipher and check the MIC against the link's counter. */
static int open_sec(const struct onrp_mac *mac, const struct onrp_sec_rx_ctr *rx,
		    const struct onrp_sec_tx_ctr *tx, uint32_t peer, struct mac_dpdu_rx *d,
		    size_t len, size_t *plain)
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
		/* Its own HPC: only one we have not seen (replay, S1), and
		 * of this association, not a recording of another one. */
		err = tx != NULL ? onrp_sec_link_check(rx, tx, sp.info.hpc, sp.hdr.sn)
				 : onrp_sec_rx_check(rx, sp.info.hpc, sp.hdr.sn);
		if (err) {
			return err == -ERANGE ? -ENOENT : -EALREADY;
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
	case ONRP_MAC_IE_RES_ALLOC:
		/* Add 1, DL: the broadcast window (6.4.3.3, R2); Add 1, DL + UL:
		 * the transfer slot; else a slot. */
		if (onrp_mac_ie_parse(ie, &v) == 0 && v.res_alloc.add &&
		    v.res_alloc.alloc_type == ONRP_MAC_ALLOC_DL) {
			d->has_win = true;
			d->win = v.res_alloc;
		} else if (onrp_mac_ie_parse(ie, &v) == 0 && v.res_alloc.add &&
			   v.res_alloc.alloc_type == ONRP_MAC_ALLOC_DL_UL) {
			d->has_xfer = true;
			d->xfer = v.res_alloc;
		} else if (onrp_mac_ie_parse(ie, &v) == 0) {
			d->has_alloc = true;
			d->alloc = v.res_alloc;
		}
		break;
	case ONRP_MAC_IE_CLUSTER_BEACON:
		if (onrp_mac_ie_parse(ie, &v) == 0) {
			d->has_cb = true;
			d->cb = v.cb;
		}
		break;
	case ONRP_MAC_IE_RD_STATUS:
		if (onrp_mac_ie_parse(ie, &v) == 0) {
			d->mem_full = v.rd_status.status == ONRP_MAC_RD_STATUS_MEMORY_FULL;
		}
		break;
	case ONRP_MAC_IE_KEEP_ALIVE:
		d->keepalive = true;
		break;
	case ONRP_MAC_IE_ROUTE_INFO:
		if (onrp_mac_ie_parse(ie, &v) == 0) {
			d->has_route_info = true;
			d->route_info = v.route_info;
		}
		break;
	case ONRP_MAC_IE_ESCAPE:
		/* cl. 6.4.1: an incorrect IE is not acted on. */
		if (onrp_mac_ie_parse(ie, &v) != 0) {
			break;
		}
		if (v.prop == 0 && v.time_corr.has_ref) {
			d->has_t2 = true;
			d->t2 = v.time_corr;
		} else if (v.prop == ONRP_MAC_PROP_ROUTE) {
			d->has_route = true;
			d->route = v.route.route;
			d->route_ie = v.route;
		} else if (v.prop == ONRP_MAC_PROP_ASK) {
			d->has_ask = true;
			d->ask = v.ask;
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

int mac_dpdu_open(const struct onrp_mac *mac, const struct onrp_sec_rx_ctr *rx,
		  const struct onrp_sec_tx_ctr *tx, uint32_t peer, bool plain_ok,
		  const uint8_t *pdu, size_t len, struct mac_dpdu_rx *d)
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
	} else if (d->hdr.type == ONRP_MAC_HDR_RD_BROADCAST) {
		if (d->hdr.tx_addr != peer) {
			return -ENOMSG; /* the window's: its parent's only */
		}
	} else if (d->hdr.type != ONRP_MAC_HDR_DATA) {
		return -ENOMSG;
	}
	if (d->hdr.sec == ONRP_MAC_SEC_NONE) {
		if (!plain_ok) {
			return -EACCES; /* S1: not acted on */
		}
	} else if (plain_ok && mac_sec_on(mac)) {
		return -EACCES; /* a pledge has no keys: not its PDU */
	} else {
		int err = open_sec(mac, rx, tx, peer, d, len, &plain);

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
