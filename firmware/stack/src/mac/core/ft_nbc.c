// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its Network Beacon on the network's beacon channel too
 * (TS 103 636-4 5.1.5: the Network Beacon "can be transmitted on a
 * limited set of channel(s) to reduce other RDs' search time";
 * beacon.network_channel, 0: none). A node that searches listens there
 * first (pt_lost.c) and learns every parent in range within one Network
 * Beacon period: each beacon names its sender's own channel and the time
 * of its next Cluster Beacon (6.4.2.2).
 *
 *  - When: in the frame of its Network Beacon, after it, in a stretch
 *    the radio is free (mac_ft_radio_free(): its children's slots, the
 *    door, its windows; a router: its PT's times) — looked for from a
 *    subslot drawn anew each time, so two parents whose frames meet do
 *    not send theirs at the same moment period after period (impl.).
 *    None in that frame: in the next one, up to NBC_FRAMES — a
 *    Network Beacon may fall into the frame of the cell's last-minute
 *    scan (ft_lms.c) every time, and it would never send one. While it
 *    is with the radio it counts as the cell's (ft_claim.c), so what is
 *    planned after it keeps off.
 *  - Listen first: the channel is no cell's own, so nothing there is
 *    this parent's resource. The radio listens for MINIMUM_LBT_PERIOD
 *    (7.2) before the start, as before a random access transmission
 *    (5.3.1), and sends nothing when it hears a signal: not this time.
 *  - What: the same message; its Time to next counts from this
 *    transmission's start (6.4.2.2).
 *  - A cell on that channel itself sends none: its own is there already.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"
#include "win_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
/* The first subslot it may start in: the beacon area and the radio's gap
 * after the beacon of this frame. */
#define FIRST (MAC_BEACON_AREA + 2U)
/* The stretches it may take: MAC_NBC_SUBSLOTS each, the first one to
 * listen in. */
#define STARTS (ONRP_PHY_SUBSLOTS_PER_FRAME - FIRST - MAC_NBC_SUBSLOTS + 1U)
/* The frames it may slip to (a last-minute scan takes one). */
#define NBC_FRAMES 8U

void mac_ft_nbc_send(struct onrp_mac *mac, uint32_t f)
{
	struct onrp_mac_ft_state *ft = &mac->ft;
	uint16_t ch = mac->cfg.beacon.network_channel;
	uint64_t t0 = mac_ft_frame_time(mac, f);
	uint32_t r;

	if (ch == 0U || ch == mac_ft_carrier(mac, f) || ft->nbc_busy) {
		return;
	}
	r = mac->env->random(mac->env->ctx) % STARTS;
	for (uint32_t i = 0; i < NBC_FRAMES * STARTS && f + i / STARTS < ft->next_cb; i++) {
		uint32_t k = i / STARTS, s = FIRST + (r + i) % STARTS;
		uint32_t tx_ss = s + MAC_NBC_SUBSLOTS - MAC_BEACON_AREA;
		uint64_t at = t0 + (uint64_t)k * ONRP_PHY_FRAME_TICKS + s * S;

		if (!mac_ft_radio_free(mac, at, at + MAC_NBC_SUBSLOTS * S)) {
			continue;
		}

		int len = mac_ft_beacon_build_late(mac, f,
						   k * 10000U +
							   tx_ss * 10000U / ONRP_PHY_SUBSLOTS_PER_FRAME,
						   ft->nonce[0], ft->nbc_buf, sizeof(ft->nbc_buf));
		const struct onrp_phy_tx tx = {
			.start_time = at + (tx_ss - s) * S,
			.handle = MAC_HANDLE(mac, MAC_H_FT_TX, MAC_NBC_SEQ | (ft->seq & 0xFFFFU)),
			.carrier = ch,
			.mcs = mac_sig_mcs(mac),
			.tx_power = mac->par.tx_power_code,
			.lbt_period = MAC_STF_GI_TICKS, /* MINIMUM_LBT_PERIOD (7.2) */
			.lbt_threshold_dbm = mac_chan_thr_max(onrp_phy_caps(mac->env->phy), ch),
			.hdr = ONRP_PHY_HDR_T1,
			.data = ft->nbc_buf,
			.len = (uint16_t)ONRP_MAX(len, 0),
		};

		if (len < 0 || onrp_phy_tx(mac->env->phy, &tx) != 0) {
			mac->stats.tx_err++;
			return;
		}
		ft->nbc_busy = true;
		ft->nbc_frame = f + k;
		ft->nbc_ss = (uint8_t)s;
		return;
	}
}

void mac_ft_nbc_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (evt->type != ONRP_PHY_EVT_OP_DONE) {
		return;
	}
	mac->ft.nbc_busy = false;
	/* Not counted with the cell's beacons (stats.tx): a copy of one. */
	if (evt->result == ONRP_PHY_OK) {
		mac->stats.nbc++;
	} else if (evt->result == ONRP_PHY_ERR_LBT_BUSY) {
		mac->stats.nbc_busy++; /* another one's there: the next period */
	} else {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "Network Beacon on channel %u: TX %s",
			mac->cfg.beacon.network_channel, onrp_phy_result_str(evt->result));
	}
}
