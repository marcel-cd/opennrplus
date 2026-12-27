// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: a cell's first scan listens before it measures (TS 103
 * 636-4 5.1.2; the measurement: ft_scan_run.c). With the network's beacon
 * channel (beacon.network_channel) every parent in range announces itself
 * there with its own channel (ft_nbc.c; 6.4.2.2 Next Cluster Channel).
 *
 *  - The new router, or the gateway as it starts, listens there for one
 *    Network Beacon period and reads the Network Beacons of every
 *    network. A router in the runs of the measurement (whole frames
 *    without an operation of its own or its PT's, MAC_SCAN_RUN_MAX at
 *    most, rule T3); a gateway in one go. A gateway's one-frame
 *    measurement does not see the cells of another gateway in range (of
 *    its network or another): it came up on a channel one of them used.
 *  - The channels they name are no candidates; all named: every one
 *    stays, and the measurement decides. Then a frame per channel.
 *  - Before: a router measured a Cluster Beacon period on each channel,
 *    to see the beacons of cells nearby in the RSSI — 20 s with ten
 *    channels. Without the beacon channel it is still so
 *    (mac_ft_scan_frames()).
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

void mac_ft_scan_listen_begin(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	bool on = !ft->rescan && mac->cfg.beacon.network_channel != 0U;

	ft->n_near = 0;
	ft->listen_left = on ? (uint16_t)ONRP_MIN(mac->par.network_period_frames +
							  MAC_SEARCH_EXTRA_FRAMES, UINT16_MAX)
			     : 0U;
}

/* The listening is over: the channels announced there are no candidates
 * (all of them: then every one stays, the measurement decides). */
static void listen_end(struct onrp_mac *mac)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint8_t k = 0;

	ft->listen_left = 0;
	ft->scan_retry = 0;
	for (uint8_t i = 0; i < ft->n_chan; i++) {
		bool near = false;

		for (uint8_t j = 0; j < ft->n_near; j++) {
			near |= ft->near[j] == ft->chan[i].carrier;
		}
		if (!near) {
			ft->chan[k++] = ft->chan[i];
		}
	}
	mac_log(mac, ONRP_MAC_LOG_INF,
		"scan: %u channel(s) announced on the beacon channel, %u of %u left to measure",
		ft->n_near, k != 0U ? k : ft->n_chan, ft->n_chan);
	ft->n_chan = k != 0U ? k : ft->n_chan;
}

bool mac_ft_scan_listen_next(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	for (uint64_t later = 0; ft->listen_left != 0U; later += ONRP_PHY_FRAME_TICKS) {
		uint64_t t = mac_earliest(mac, now, ONRP_PHY_OP_RX) + later;
		uint16_t run = ft->listen_left;

		if (ft->resv[1].valid) { /* on its parent's grid: as the measurement's runs */
			uint16_t most = (uint16_t)ONRP_MIN(ft->listen_left, MAC_SCAN_RUN_MAX);
			uint32_t f;

			if (!mac_ft_quiet_frame(mac, t, &f)) {
				mac_ft_scan_no_frame(mac, now); /* none in reach: not now */
				return true; /* the scan stops here, measuring nothing */
			}
			ft->scan_frame = f;
			t = mac_ft_frame_time(mac, f);
			run = mac_ft_quiet_run(mac, f, most);
		}

		const struct onrp_phy_rx rx = {
			.start_time = t,
			.handle = MAC_HANDLE(mac, MAC_H_FT_SCAN, ++ft->scan_seq),
			.duration = (uint32_t)run * ONRP_PHY_FRAME_TICKS,
			.carrier = mac->cfg.beacon.network_channel,
			.mode = ONRP_PHY_RX_CONTINUOUS,
			.receiver_filter = 0, /* beacons: no Receiver ID */
		};
		int err = onrp_phy_rx(mac->env->phy, &rx);

		if (err == 0) {
			ft->scan_run = run;
			return true;
		}
		if (err != -EBUSY || later >= MAC_SCAN_WAIT_FRAMES * ONRP_PHY_FRAME_TICKS) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "scan: listening on channel %u refused (%d)",
				rx.carrier, err);
			listen_end(mac);
		}
	}
	return false;
}

/* A Network Beacon heard there, of any network: its sender's channel. */
static void listen_heard(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	struct onrp_mac_hdr hdr;
	struct mac_beacon b;
	uint16_t ch;

	if (rx->truncated || mac_rx_decode(rx->data, rx->len, onrp_phy_network_id(mac->env->phy),
					   true, &hdr, &b) != 0 ||
	    b.kind != ONRP_MAC_BEACON_NETWORK) {
		return;
	}
	ch = b.nb.next_cluster_channel;
	for (uint8_t i = 0; i < ft->n_near; i++) {
		if (ft->near[i] == ch) {
			return;
		}
	}
	if (ch != 0U && ft->n_near < ONRP_MAC_CHAN_MAX) {
		ft->near[ft->n_near++] = ch;
	}
}

bool mac_ft_scan_listen_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_ft_state *ft = mac->ft;

	if (ft->listen_left == 0U) {
		return false;
	}
	if (evt->type == ONRP_PHY_EVT_RX) {
		listen_heard(mac, &evt->rx);
		return true;
	}
	if (evt->type != ONRP_PHY_EVT_OP_DONE) {
		return true;
	}
	if (mac_ran(evt->result)) {
		ft->listen_left -= ONRP_MIN(ft->listen_left, ft->scan_run);
		ft->scan_retry = 0;
	} else if ((evt->result == ONRP_PHY_ERR_LATE || evt->result == ONRP_PHY_ERR_CONFLICT) &&
		   ft->scan_retry < MAC_SCAN_RETRIES) {
		ft->scan_retry++; /* the same frames again, from the next free ones */
	} else {
		mac_log(mac, ONRP_MAC_LOG_WRN, "scan: listening on the beacon channel %s",
			onrp_phy_result_str(evt->result));
		ft->listen_left = 0;
	}
	if (ft->listen_left == 0U) {
		listen_end(mac);
	}
	mac_ft_scan_next(mac, evt->time);
	return true;
}
