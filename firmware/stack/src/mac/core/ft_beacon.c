// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the beacon PDUs (TS 103 636-4 5.8.2), built with the
 * PDU codec, in plain text (S1: beacons go unsecured or with a one-time
 * HPC, never "Resynchronizing HPC"; OpenNR+ sends them unsecured):
 *
 *   MAC Header Type     Beacon, MAC security not used       6.3.2
 *   Beacon header       Network ID 24 MSB, own Long RD ID   6.3.3.2
 *   Network Beacon      or: Cluster Beacon + Random Access  6.4.2.2 / 6.4.2.3, 6.4.3.4
 *                       Resource IE (always follows it)
 *   RD capability short CB_MC = 1 (mac.md: Association     6.4.3.15
 *                       Control CB_M = 1)
 *   Access Token        the Beacon Nonce ("if MAC security  6.4.3.19
 *                       is not used", 5.8.2)
 *   Route Info          sink, route cost                    6.4.3.2
 *   Load Info           the children it may have, the       6.4.3.10
 *                       shares it has
 *   Joining Information the CoJP endpoint, only while       6.4.3.17
 *                       joining is open (ft_join.c, J2)
 *   Padding IE          up to the transport block (tb.c)    5.6, 6.4.3.8
 *
 * Mux headers with a length (MAC_Ext 01, the codec's choice). With MCS1
 * the Network Beacon is 41 octets, the Cluster Beacon 46 (3 subslots
 * each, padded to 69); the Joining Information IE adds 5: all inside the
 * beacon area (2 slots; at MCS0 50 octets, so the Cluster Beacon leaves
 * the Load Info IE out while joining is open). The door
 * the RACH IE announces comes from the frame map (fmap.c) without the
 * subslots the last-minute scan found busy (ft_lms.c, 5.3.2).
 */

#include <errno.h>

#include <onrp/mac.h>
#include <onrp/util.h>

#include "assoc_priv.h"


void mac_ft_cb_ie(const struct onrp_mac *mac, uint32_t f, uint32_t off_us,
		  struct onrp_mac_ie_val *v)
{
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_CLUSTER_BEACON};
	/* SFN = frame number mod 256 (8-bit field; the wrap is implied,
	 * digest 9.6). No Clusters Max TX Power: then the beacon's PLCF TX
	 * power is the maximum (5.1.6), which is radio.tx_power_dbm. No
	 * Frame Offset (slot 0). Next Channel and Time to next only while a
	 * channel change is announced (rule F1, ft_chmove.c): else the next
	 * Cluster Beacon follows the period signalled here (ft.c). */
	v->cb.sfn = (uint8_t)f;
	v->cb.nb_period = mac->par.nb_period_code;
	v->cb.cb_period = mac->par.cb_period_code;
	v->cb.count_to_trigger = mac->par.count_to_trigger_code;
	v->cb.rel_quality = mac->par.rel_quality_code;
	v->cb.min_quality = mac->par.min_quality_code;
	(void)mac_ft_chmove_ie(mac, f, off_us, &v->cb);
}

/* The door (doc/stack/mac.org, frame map): every rach.every_frames frames
 * from frame door_phase (a router's from its plan, T3), the announced part
 * of the door area. */
void mac_ft_rach_ie(const struct onrp_mac *mac, uint32_t f, struct onrp_mac_ie_val *v)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint32_t every = mac->cfg.rach.every_frames;
	uint32_t rem = (f + every - mac->ft->door_phase % every) % every;
	uint8_t len = fm->door_ann_len;
	/* Whole slots when it is a slot multiple, else subslots. */
	bool slots = len % 2U == 0U;
	uint8_t n = slots ? len / 2U : len;

	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RACH};
	v->rach.repeat = ONRP_MAC_REPEAT_FRAMES; /* Repeat 01: every Repetition frames */
	v->rach.repetition = (uint8_t)every;
	/* Until changed (every Cluster Beacon repeats it); 0 frames when
	 * the whole door area was busy: no resource this period (impl.). */
	v->rach.validity = len > 0 ? 0xFF : 0;
	if (rem != 0) {
		/* Not a door frame: valid from the next door frame's SFN on
		 * (SFN flag 1); else from this frame on (6.4.3.4 / 6.4.3.3). */
		v->rach.sfn = true;
		v->rach.sfn_value = (uint8_t)(f + every - rem);
	}
	v->rach.res.start_subslot = fm->door_ann_start;
	v->rach.res.len_slots = slots;
	v->rach.res.length = n;
	/* One RA transmission may fill the door (4-bit field). */
	v->rach.max_len_slots = slots;
	v->rach.max_rach_length = (uint8_t)ONRP_MIN(n, 15U);
	v->rach.cw_min_sig = mac->cfg.rach.cw_min_sig;
	v->rach.cw_max_sig = mac->cfg.rach.cw_max_sig;
	v->rach.dect_delay = false; /* response from subslot n + D + 1 */
	v->rach.response_window = MAC_RACH_RESP_WINDOW;
}

static void network_beacon(const struct onrp_mac *mac, uint32_t f, uint32_t late_us,
			   struct onrp_mac_ie_val *v)
{
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_NETWORK_BEACON};
	v->nb.nb_period = mac->par.nb_period_code;
	v->nb.cb_period = mac->par.cb_period_code;
	/* Where that Cluster Beacon is: here, or after a channel change (F1). */
	v->nb.next_cluster_channel = mac_ft_carrier(mac, mac->ft->next_cb);
	/* From the start of this packet (frame f, or late_us into it) to
	 * the next Cluster Beacon (6.4.2.2); frames are 10 ms. */
	v->nb.time_to_next_us = (mac->ft->next_cb - f) * 10000U - late_us;
}

/* How full it is (6.4.3.10; rule A1): the children it may have and the
 * shares that route and that do not. The traffic load is not measured
 * (0). In both beacons: a node that searches on the network's beacon
 * channel chooses from the Network Beacons (ft_nbc.c). */
#define LOAD_IE_LEN 7U /* its mux header and 5 octets */

static void load_info(const struct onrp_mac *mac, struct onrp_mac_ie_val *v)
{
	unsigned int max = mac_ft_children_max(mac), ft = 0, all = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		all += mac->ft->child[i].used;
		ft += mac->ft->child[i].used && mac->ft->child[i].ft_mode;
	}
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_LOAD_INFO};
	v->load_info.max_assoc = (uint16_t)max;
	v->load_info.ft_share = onrp_mac_load_share(ft, max);
	v->load_info.has_pt = true;
	v->load_info.pt_share = onrp_mac_load_share(all - ft, max);
}

static int build(const struct onrp_mac *mac, uint8_t kind, uint32_t f, uint32_t late_us,
		 uint32_t nonce, uint8_t *buf, size_t cap)
{
	struct onrp_phy *phy = mac->env->phy;
	/* 4.2.3.1: the 24 MSB of the Network ID go into the Beacon
	 * header, the 8 LSB into the physical header. */
	const struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_NONE,
		.type = ONRP_MAC_HDR_BEACON,
		.nid_msb24 = onrp_phy_network_id(phy) >> 8,
		.tx_addr = mac->long_id,
	};
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val v;
	int err = onrp_mac_pdu_begin(&b, buf, cap, &h);

	if (err >= 0 && kind == ONRP_MAC_BEACON_CLUSTER) {
		mac_ft_cb_ie(mac, f, 0, &v);
		err = onrp_mac_pdu_add(&b, &v);
		if (err >= 0) {
			mac_ft_rach_ie(mac, f, &v);
			err = onrp_mac_pdu_add(&b, &v);
		}
	} else if (err >= 0) {
		network_beacon(mac, f, late_us, &v);
		err = onrp_mac_pdu_add(&b, &v);
	}
	if (err >= 0) {
		int extra = (int)onrp_phy_caps(phy)->mcs_max - (int)mac->par.mcs;

		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RD_CAP_SHORT};
		v.rd_cap_short.max_mcs = (uint8_t)ONRP_CLAMP(extra, 0, 3);
		v.rd_cap_short.cb_mc = true;
		v.rd_cap_short.harq_fb_delay = (uint8_t)ONRP_MIN(onrp_phy_harq_delay(phy), 6U);
		err = onrp_mac_pdu_add(&b, &v);
	}
	if (err >= 0) {
		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ACCESS_TOKEN};
		v.access_token.nonce = nonce;
		err = onrp_mac_pdu_add(&b, &v);
	}
	if (err >= 0) {
		v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ROUTE_INFO};
		v.route_info.sink_addr = mac->ft->route_sink;
		v.route_info.route_cost = mac->ft->route_cost;
		/* C1: no beacon carries the CDC's number (-5 C.2.1.1 is not
		 * followed here): the field is 0, the number goes by unicast
		 * (ft_resp.c; -4 6.4.3.20 allows it there). */
		v.route_info.app_seq = 0U;
		err = onrp_mac_pdu_add(&b, &v);
	}
	if (err >= 0 && mac->join_until != 0U) {
		/* ft.c closed it first if its time was up */
		mac_ft_joining_ie(&v);
		err = onrp_mac_pdu_add(&b, &v);
	}
	if (err >= 0) {
		/* Only while the beacon stays in its area (a Cluster Beacon at
		 * MCS0 with the Joining Information IE would not): without it
		 * a node asks a full parent, as before. */
		load_info(mac, &v);
		if (onrp_phy_subslots_for(mac_sig_mcs(mac), onrp_mac_pdu_len(&b) + LOAD_IE_LEN) <=
		    (int)MAC_BEACON_AREA) {
			err = onrp_mac_pdu_add(&b, &v);
		}
	}
	if (err >= 0) {
		err = mac_tb_fill(&b, mac_sig_mcs(mac), 0);
	}
	return err < 0 ? err : (int)onrp_mac_pdu_len(&b);
}

int mac_ft_beacon_build(const struct onrp_mac *mac, uint8_t kind, uint32_t frame,
			uint32_t nonce, uint8_t *buf, size_t cap)
{
	int len = build(mac, kind, frame, 0U, nonce, buf, cap);
	int ss = len > 0 ? onrp_phy_subslots_for(mac_sig_mcs(mac), (size_t)len) : 0;

	/* The beacon area is 2 slots (decision c); a longer beacon would run
	 * into block 0 of this frame. */
	if (ss > (int)MAC_BEACON_AREA || ss < 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "beacon of %d octets: %d subslots, beacon area %u",
			len, ss, MAC_BEACON_AREA);
	}
	return len;
}

int mac_ft_beacon_build_late(const struct onrp_mac *mac, uint32_t frame, uint32_t late_us,
			     uint32_t nonce, uint8_t *buf, size_t cap)
{
	return build(mac, ONRP_MAC_BEACON_NETWORK, frame, late_us, nonce, buf, cap);
}

int onrp_mac_app_seq_set(struct onrp_mac *mac, uint8_t seq)
{
	if (mac == NULL) {
		return -EINVAL;
	}
	mac->ft->app_seq = seq; /* the answers to its children carry it (ft_word.c) */
	return 0;
}

uint8_t onrp_mac_app_seq(const struct onrp_mac *mac)
{
	return mac != NULL ? mac->ft->app_seq : 0U;
}

uint8_t onrp_mac_parent_app_seq(const struct onrp_mac *mac, uint32_t *sink)
{
	*sink = mac != NULL ? mac->pt->ft.route_sink : 0U;
	return mac != NULL ? mac->pt->ft.app_seq : 0U;
}
