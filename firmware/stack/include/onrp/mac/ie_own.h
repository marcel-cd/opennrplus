// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+'s own MAC information elements, in the IE type the standard
 * keeps for proprietary extensions (TS 103 636-4 cl. 6.3.4). Part of
 * <onrp/mac/ie.h>; include that.
 */

#ifndef ONRP_MAC_IE_OWN_H_
#define ONRP_MAC_IE_OWN_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* OpenNR+ time correction (T2) — proprietary IE. cl. 6.3.4 reserves 111110
 * / short 11110 "for proprietary extensions" and defines no sub-header.
 * Value: signed modem ticks (69.12 MHz), the measured uplink STF minus
 * the parent's slot grid, > 0 = the child is late (impl.). On air (impl.):
 *   short  ONRP_MAC_IE_SHORT1_ESCAPE (0xFE) + 1 octet: int8 ticks;
 *   normal ONRP_MAC_IE_ESCAPE (0x7E, length 5): sub-type octet
 *          ONRP_MAC_PROP_TIME_CORR, then int32 big endian;
 *   tagged ONRP_MAC_IE_ESCAPE (0x7E, length 5): sub-type octet
 *          ONRP_MAC_PROP_TIME_CORR_REF, then the uplink it was measured
 *          on — RV (2 bits) | joining (2) | MAC sequence number (12) —
 *          then int16 big endian (the DL PDU is sealed before the
 *          uplink it answers, so it carries the correction of an
 *          earlier one, doc/stack/mac.org "T2 implementation"). Joining:
 *          is it open at the parent (J2), said in sealed answers only;
 *          0 from one that does not say.
 * The sub-type octet keeps 111110 open for further OpenNR+ IEs; another
 * sub-type decodes as -ENOTSUP. */
#define ONRP_MAC_PROP_TIME_CORR     0x01U
#define ONRP_MAC_PROP_TIME_CORR_REF 0x02U

enum onrp_mac_joining {
	ONRP_MAC_JOINING_NOT_SAID = 0,
	ONRP_MAC_JOINING_CLOSED,
	ONRP_MAC_JOINING_OPEN,
};

struct onrp_mac_time_corr {
	int32_t ticks;       /* tagged form: -32768..32767 */
	bool has_ref;        /* the tagged form (normal escape only) */
	uint16_t ref_sn;     /* the uplink's MAC sequence number, 12 bit */
	uint8_t ref_rv;      /* its DF Redundancy Version, 0..3 */
	uint8_t joining;     /* enum onrp_mac_joining (tagged form only) */
};

/* OpenNR+ airtime IE — proprietary, in an accepted
 * Association Response: what the standard leaves to the implementation
 * of the link the FT chose for the PT (<onrp/mac/airtime.h>); the
 * Resource Allocation IE carries its Repetition and Length, none: random
 * access only. On air (impl.): ONRP_MAC_IE_ESCAPE (length 3): sub-type
 * octet ONRP_MAC_PROP_AIRTIME, then Always listen (1 bit) | reserved (3)
 * | Length (4: subslots of its part), then Listen every (8: the PT
 * listens in every n-th allocation, 1..255). */
#define ONRP_MAC_PROP_AIRTIME 0x03U

struct onrp_mac_airtime_ie {
	uint8_t length;       /* 1..15 subslots */
	uint8_t listen_every; /* 1..255 */
	bool always_listen;   /* its receiver on between its operations */
	uint8_t mcs;          /* the link's MCS, 0..11 */
};

/* OpenNR+ route IE (rule E1) — proprietary: the parent makes a
 * child a router, or ends it; the standard has no message for it (-4
 * 6.3.4). Repeated in the parent's answers until the child re-associates
 * as a router (setup cause "change operating mode", 6.4.2.4), with the
 * channels the cells near the parent use — its own, its parent's, its
 * routers' — for the new router's cell to keep off (doc/stack/mesh.org
 * section 12). On air (impl.): ONRP_MAC_IE_ESCAPE (length 2 + 2n):
 * sub-type octet ONRP_MAC_PROP_ROUTE, then Route (1 bit: 1 route, 0 no
 * longer) | Need (1 bit: for a node that asked, "route for me"; it waits
 * longer for its first child, E1) | reserved (3) | n (3 bits, 0..6), then
 * n × (reserved (3) | channel (13), big endian). */
#define ONRP_MAC_PROP_ROUTE 0x04U
#define ONRP_MAC_ROUTE_CH_MAX 6U

struct onrp_mac_route_ie {
	bool route;
	bool need;
	uint8_t n_ch;
	uint16_t ch[ONRP_MAC_ROUTE_CH_MAX];
};

/* OpenNR+ "route for me" IE (rule E1) — proprietary: a node
 * that finds no parent asks for a router in an RD Broadcast (-4 6.3.3.4)
 * that names nobody (doc/stack/mesh.org section 1);
 * a member that heard it and may route passes it to its parent in its
 * next uplink, which decides. On air (impl.): ONRP_MAC_IE_ESCAPE (length
 * 7): sub-type octet ONRP_MAC_PROP_ASK, then Plain (1 bit: the asker's
 * broadcast was not sealed — a pledge) | reserved (7), the asker's Long
 * RD ID (32), the RSSI the member heard it with (int8, dBm; 0 in the
 * asker's own). */
#define ONRP_MAC_PROP_ASK 0x05U

struct onrp_mac_ask_ie {
	uint32_t asker;
	int8_t rssi_dbm;
	bool plain;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_IE_OWN_H_ */
