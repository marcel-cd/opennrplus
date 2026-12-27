// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the RD Capability IE we send (TS 103 636-4 6.4.3.5) — in our
 * Association Requests and Responses: the release, the operating modes
 * (a PT that may route says both, rule E1), the radio's capabilities.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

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
	bool ft = MAC_FT(mac);

	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RD_CAP};
	/* A.2.0: Release 2 — the release of this MAC, not the modem's
	 * version number. No Group Assignment (R2), no paging; the FT
	 * (gateway, sink) runs the mesh beacons; scheduled access; DLC
	 * service type 2, the one the data service sends (TS 103 636-5
	 * B.1.2: one type alone is allowed; code 2, Table 6.4.3.5-1, as
	 * TS 103 874-2 7.3.4.3.5 sets it, doc/stack/dlc.org). */
	v->rd_cap.release = 2;
	/* A PT that may route (rule E1): both modes, mesh. */
	v->rd_cap.op_modes = ft ? ONRP_MAC_OP_FT : mac_pt_can_route(mac) ? ONRP_MAC_OP_FT_PT
								    : ONRP_MAC_OP_PT;
	v->rd_cap.mesh = ft || v->rd_cap.op_modes == ONRP_MAC_OP_FT_PT;
	v->rd_cap.scheduled = true;
	v->rd_cap.mac_security = mac_sec_on(mac) ? 1U : 0U;
	v->rd_cap.dlc_service = 2;
	/* The modem counts power classes from 1 (class II = "2",
	 * doc/stack/mac.org); the IE from 0 (6.4.3.5). */
	v->rd_cap.phy.power_class =
		(uint8_t)(b != NULL && b->power_class > 0 ? ONRP_MIN(b->power_class - 1U, 7U) : 0U);
	v->rd_cap.phy.max_nss_rx = pow2_code(c->spatial_streams);
	v->rd_cap.phy.rx_gain = (uint8_t)ONRP_CLAMP(gain, 0, 8);
	/* PT: at most its fixed MCS too (what its buffers take). */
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

	if (onrp_sec_tx_next(tx, &sn, &hpc) != 0) {
		return -EOVERFLOW; /* the counter at its end (S1, sec.h) */
	}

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
	if (!MAC_FT(mac)) {
		ind.assoc.pledge = mac->pledge;
	}
	mac_indicate(mac, &ind);
}
