// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Network / Cluster Beacon messages — TS 103 636-4 cl. 6.4.2.2, 6.4.2.3. */

#include "util.h"

ZTEST(mac_msg_beacon, test_network_beacon_all)
{
	/* Octet 0: TX power (bit 3), Current (5), 2 extra channels (6-7);
	 * periods 4000 / 2000 ms (codes 6 / 6); next channel 1657; Time to
	 * next 2 000 000 µs; Clusters Max TX Power 10 dBm (code 1010);
	 * current channel 1659; extra channels 1661, 1663. */
	const uint8_t v[] = {0x16, 0x66, 0x06, 0x79, 0x00, 0x1E, 0x84, 0x80, 0x0A,
			     0x06, 0x7B, 0x06, 0x7D, 0x06, 0x7F};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_NETWORK_BEACON);

	x.nb = (struct onrp_mac_network_beacon){
		.tx_power = true, .current = true, .n_nb_channels = 2,
		.nb_period = ONRP_MAC_NB_PERIOD_4000MS, .cb_period = ONRP_MAC_CB_PERIOD_2000MS,
		.next_cluster_channel = 1657, .time_to_next_us = 2000000,
		.clusters_max_tx_power = 10, .current_cluster_channel = 1659,
		.nb_channels = {1661, 1663},
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_msg_beacon, test_network_beacon_min)
{
	const uint8_t v[] = {0x08, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_NETWORK_BEACON);

	x.nb.power_const = true;
	x.nb.nb_period = ONRP_MAC_NB_PERIOD_100MS;
	x.nb.time_to_next_us = 1;
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_msg_beacon, test_network_beacon_reject)
{
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_NETWORK_BEACON);
	struct onrp_mac_ie_val want = ie_val(ONRP_MAC_IE_NETWORK_BEACON);
	/* Reserved bits of octet 0 and of the channel field are ignored. */
	const uint8_t res[] = {0xE0, 0x00, 0xE6, 0x79, 0, 0, 0, 0};
	uint8_t buf[16];

	RX_ERR(ONRP_MAC_IE_NETWORK_BEACON, -EBADMSG, 0x00, 0x70, 0, 0, 0, 0, 0, 0); /* NB 7 */
	RX_ERR(ONRP_MAC_IE_NETWORK_BEACON, -EBADMSG, 0x00, 0x0B, 0, 0, 0, 0, 0, 0); /* CB 11 */
	RX_ERR(ONRP_MAC_IE_NETWORK_BEACON, -EBADMSG, 0x10, 0x00, 0, 0, 0, 0, 0, 0,
	       0x03); /* Clusters Max TX Power code 0011 reserved (Table 6.2.1-3b) */
	want.nb.next_cluster_channel = 0x679;
	check_rx(ONRP_MAC_IE_NETWORK_BEACON, res, sizeof(res), &want);

	x.nb.cb_period = 11;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.nb.cb_period = 0;
	x.nb.next_cluster_channel = 0x2000;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.nb.next_cluster_channel = 0;
	x.nb.n_nb_channels = 4;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST(mac_msg_beacon, test_cluster_beacon_all)
{
	/* SFN 0x2A; TX power, FO, Next Channel, TimeToNext (bits 3, 5, 6, 7);
	 * periods 6 / 6; countToTrigger 3 times (2), RelQuality 3 dB (1),
	 * MinQuality 9 dB (3); 10 dBm; FO 5; channel 1657; 100 000 µs. */
	const uint8_t v[] = {0x2A, 0x17, 0x66, 0x27, 0x0A, 0x05, 0x06, 0x79,
			     0x00, 0x01, 0x86, 0xA0};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_CLUSTER_BEACON);

	x.cb = (struct onrp_mac_cluster_beacon){
		.sfn = 0x2A, .tx_power = true, .fo = true, .next_channel = true,
		.time_to_next = true, .nb_period = 6, .cb_period = 6, .count_to_trigger = 2,
		.rel_quality = 1, .min_quality = 3, .clusters_max_tx_power = 10,
		.frame_offset = 5, .next_cluster_channel = 1657, .time_to_next_us = 100000,
	};
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_msg_beacon, test_cluster_beacon_onrp)
{
	/* doc/stack/mac.org defaults: CB 2000 ms, NB 4000 ms, no options. */
	const uint8_t v[] = {0xC8, 0x08, 0x66, 0xF0};
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_CLUSTER_BEACON);

	x.cb.sfn = 200;
	x.cb.power_const = true;
	x.cb.nb_period = onrp_mac_nb_period_code(4000);
	x.cb.cb_period = onrp_mac_cb_period_code(2000);
	x.cb.count_to_trigger = 15; /* 256 times: all 16 codes valid (digest 9.8) */
	check_ie(&x, v, sizeof(v));
}

ZTEST(mac_msg_beacon, test_cluster_beacon_reject)
{
	struct onrp_mac_ie_val x = ie_val(ONRP_MAC_IE_CLUSTER_BEACON);
	uint8_t buf[16];

	RX_ERR(ONRP_MAC_IE_CLUSTER_BEACON, -EBADMSG, 0x00, 0x00, 0x6F, 0x00); /* CB 15 */
	RX_ERR(ONRP_MAC_IE_CLUSTER_BEACON, -EBADMSG, 0x00, 0x00, 0x96, 0x00); /* NB 9 */
	RX_ERR(ONRP_MAC_IE_CLUSTER_BEACON, -EBADMSG, 0x00, 0x10, 0x66, 0x00, 0x01);
	RX_ERR(ONRP_MAC_IE_CLUSTER_BEACON, -EMSGSIZE, 0x00, 0x01, 0x66, 0x00, 0x00);

	x.cb.count_to_trigger = 16;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.cb.count_to_trigger = 0;
	x.cb.rel_quality = 4;
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
	x.cb.rel_quality = 0;
	x.cb.tx_power = true; /* Clusters Max TX Power 0 is reserved */
	zassert_equal(onrp_mac_ie_payload_encode(&x, buf, sizeof(buf)), -EINVAL);
}

ZTEST_SUITE(mac_msg_beacon, NULL, NULL, NULL, NULL, NULL);
