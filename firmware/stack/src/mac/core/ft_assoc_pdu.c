// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the Association Response PDU (TS 103 636-4 5.8.5,
 * 6.4.2.5) for the verdict ft_assoc.c reached — what it carries is
 * described there (step 3, 4).
 */

#include <errno.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "data_priv.h"

static int add(struct onrp_mac_pdu_builder *b, const struct onrp_mac_ie_val *v, int err)
{
	return err < 0 ? err : onrp_mac_pdu_add(b, v);
}

/* The Association Response PDU (ft_assoc.c's answer). */
int mac_ft_assoc_resp_build(struct onrp_mac *mac, const struct mac_updu *u,
			    const struct mac_ft_verdict *vd, struct onrp_sec_tx_ctr *tx,
			    uint8_t *buf, size_t cap)
{
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_ASSOC_RESP};
	uint32_t peer = u->hdr.tx_addr;
	uint16_t sn;
	uint32_t hpc;

	onrp_sec_tx_next(tx, &sn, &hpc);

	int err = mac_updu_begin(mac, &b, buf, cap, peer, sn, hpc, vd->sec);

	/* 6.4.2.5: accepted with the request's HARQ configuration and all
	 * its flows; or rejected with cause and rejectTime. */
	v.assoc_resp.accepted = vd->ok;
	v.assoc_resp.n_flows = ONRP_MAC_FLOWS_ALL;
	v.assoc_resp.reject_cause = vd->cause;
	v.assoc_resp.reject_timer = vd->timer;
	err = add(&b, &v, err);
	mac_rd_cap_fill(mac, &v);
	err = add(&b, &v, err);
	/* 5.8.5, 6.4.3.18: no beacon monitoring if it asked so (T2) and its
	 * link has an allocation (4.7); a router asks to keep it (4.5c). The
	 * FT's ULPeriod is binding. */
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ASSOC_CTRL};
	v.assoc_ctrl.cb_m = vd->lk.repetition != 0 && (!u->has_ctrl || u->ctrl.cb_m);
	v.assoc_ctrl.ul_period = mac->par.ul_period_code;
	err = add(&b, &v, err);
	if (vd->ok && vd->alloc.valid) {
		mac_alloc_ie(&vd->alloc, &mac->ft.fm, &v);
		err = add(&b, &v, err);
	}
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_SOURCE_ROUTING};
	if (vd->ok && mac_ft_sr(mac, &v.sr)) {
		err = add(&b, &v, err); /* -4 5.13.2: unicast to a member (4.5d) */
	}
	if (vd->ok) {
		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ESCAPE,
					     .prop = ONRP_MAC_PROP_AIRTIME};
		v.airtime.length = vd->lk.length;
		v.airtime.listen_every = vd->lk.listen_every;
		v.airtime.always_listen = vd->lk.always_listen;
		v.airtime.mcs = mac->par.mcs; /* the network's (4.10) */
		err = add(&b, &v, err);
	}
	if (u->secured && u->has_token) {
		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ACCESS_TOKEN};
		v.access_token.nonce = u->hpc; /* the Association Nonce (5.8.5) */
		err = add(&b, &v, err);
	}
	return err < 0 ? err : mac_updu_end(mac, &b, peer, sn, hpc, vd->sec);
}
