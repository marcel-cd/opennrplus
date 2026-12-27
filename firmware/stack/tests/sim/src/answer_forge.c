// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* PDUs into a node's answer window (answer_forge.h). */

#include <string.h>

#include <zephyr/ztest.h>

#include "../../../src/mac/core/data_priv.h"
#include "../../../src/mac/core/parent_priv.h"
#include "answer_forge.h"
#include "scenario.h"

static struct rec seen;
static struct onrp_phy *radio;

void answer_forge_init(struct onrp_sim *w, int32_t x, int32_t y)
{
	radio = raw_radio(w, node_at(w, x, y), &seen);
}

uint64_t answer_forge_window(struct onrp_sim *w, const struct onrp_mac *pt, bool trying,
			     uint32_t ms)
{
	const struct onrp_mac_pt_ra *ra = &pt->pt->ra;

	for (uint32_t t = 0; t < ms; t++) {
		if (ra->job == MAC_RA_REQUEST && ra->rx_open && pt->pt->look.trying == trying) {
			return mac_pt_ra_window_open(pt, ra->tx_frame, ra->tx_time);
		}
		onrp_sim_run_for(w, MS(1));
	}
	return 0;
}

uint16_t answer_forge_build(const struct onrp_mac *ft, const struct onrp_mac *pt,
			    const struct onrp_mac_child *c, enum answer_forge how, uint8_t *buf,
			    size_t cap)
{
	static struct onrp_mac other;
	static struct mac_updu u;
	struct onrp_sec_tx_ctr tx = c->tx; /* a copy: the cell's own goes on untouched */
	struct mac_ft_verdict vd;
	int len;

	zassert_true(c->used && c->long_id == pt->long_id && c->alloc.valid, "no slot to offer");
	vd = (struct mac_ft_verdict){.ok = true, .sec = how != ANSWER_PLAIN, .lk = c->lk,
				     .alloc = c->alloc};
	memset(&u, 0, sizeof(u));
	u.hdr.tx_addr = pt->long_id;
	u.secured = true;
	u.has_token = how != ANSWER_NO_NONCE;
	u.hpc = pt->pt->ra.req_hpc; /* the Association Nonce (5.8.5) */
	other = *ft;
	other.long_id = how == ANSWER_SENDER ? ANSWER_OTHER_ID : ft->long_id;
	len = mac_ft_assoc_resp_build(&other, &u, &vd, &tx, buf, cap);
	zassert_true(len > 0, "response not built (%d)", len);
	if (how == ANSWER_MIC) {
		buf[len - 8] ^= 0x01;
	}
	return (uint16_t)len;
}

void answer_forge_send(struct onrp_sim *w, const struct onrp_mac *ft, const struct onrp_mac *pt,
		       uint64_t t, const uint8_t *pdu, uint16_t len)
{
	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = 0x777,
		.carrier = mac_pt_ra_carrier(pt, t),
		.receiver_id = onrp_phy_short_id(pt->env->phy),
		.mcs = mac_sig_mcs(ft),
		.tx_power = onrp_phy_tx_power_code(10),
		.hdr = ONRP_PHY_HDR_T2_NO_HARQ,
		.data = pdu,
		.len = len,
	};

	memset(&seen, 0, sizeof(seen));
	zassert_ok(onrp_phy_short_id_set(radio, onrp_phy_short_id(ft->env->phy)));
	zassert_ok(onrp_phy_tx(radio, &tx));
	/* The window ends with the PDU, or after its time (pt_ra.c). */
	for (int i = 0; i < 60 && pt->pt->ra.rx_open; i++) {
		onrp_sim_run_for(w, MS(1));
	}
	onrp_sim_run_for(w, MS(2));
	zassert_not_null(rec_done(&seen, 0x777), "not sent");
	zassert_equal(rec_done(&seen, 0x777)->result, ONRP_PHY_OK, "not sent: %s",
		      onrp_phy_result_str(rec_done(&seen, 0x777)->result));
}

struct answer_kept answer_keep(const struct onrp_mac *pt)
{
	struct answer_kept k = {
		.parent = pt->pt->parent_id, .syncs = pt->stats.syncs, .lost = pt->stats.lost,
		.assoc_ok = pt->stats.assoc_ok, .releases = pt->stats.releases,
		.told_cell = pt->pt->as.told_cell, .short_id = pt->pt->ft.short_id,
	};

	memcpy(&k.alloc, &pt->pt->as.alloc, sizeof(k.alloc));
	return k;
}

void answer_kept(const struct onrp_mac *pt, const struct answer_kept *k, const char *what)
{
	zassert_equal(pt->pt->as.state, ONRP_MAC_ASSOC_DONE, "%s: not associated", what);
	zassert_equal(pt->pt->parent_id, k->parent, "%s: another parent", what);
	zassert_equal(pt->pt->ft.short_id, k->short_id, "%s", what);
	zassert_equal(pt->stats.syncs, k->syncs, "%s: it lost its parent", what);
	zassert_equal(pt->stats.lost, k->lost, "%s", what);
	zassert_equal(pt->stats.assoc_ok, k->assoc_ok, "%s: taken as its answer", what);
	zassert_equal(pt->stats.releases, k->releases, "%s: released", what);
	zassert_equal(pt->pt->as.told_cell, k->told_cell, "%s: the report counts as told", what);
	zassert_mem_equal(&pt->pt->as.alloc, &k->alloc, sizeof(k->alloc), "%s: another slot", what);
}
