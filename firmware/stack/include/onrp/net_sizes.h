// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * How much the OpenNR+ data service (<onrp/net.h>) holds: the lengths of
 * its messages, its buffers and tables. From the settings file where the
 * firmware chooses (Kconfig.net, Kconfig.conf). Included by <onrp/net.h>.
 */

#ifndef ONRP_NET_SIZES_H_
#define ONRP_NET_SIZES_H_

/* The largest CVG SDU (application payload) segmented or reassembled;
 * the buffers below are of this size. TS 103 874-2 9.2.6 asks for 1 500.
 * SDUs waiting to be sent / being reassembled, all peers together. The
 * settings file's (Kconfig.conf). */
#define ONRP_NET_SDU_MAX ((unsigned int)CONFIG_ONRP_NET_SDU_MAX)
/* Buffers of two sizes: short ones for messages up to
 * ONRP_NET_SDU_SHORT octets — most — and a few long ones of
 * ONRP_NET_SDU_MAX, the firmware's choice (0: short messages only). A
 * short message takes a long buffer when no short one is free. */
#define ONRP_NET_SDU_SHORT ((unsigned int)CONFIG_ONRP_NET_SDU_SHORT)
#define ONRP_NET_TX_SHORT  ((unsigned int)CONFIG_ONRP_NET_TX_BUFS)
#define ONRP_NET_RX_SHORT  ((unsigned int)CONFIG_ONRP_NET_RX_BUFS)
#define ONRP_NET_TX_LONG   ((unsigned int)CONFIG_ONRP_NET_TX_LONG_BUFS)
#define ONRP_NET_RX_LONG   ((unsigned int)CONFIG_ONRP_NET_RX_LONG_BUFS)
#define ONRP_NET_TX_BUFS   (ONRP_NET_TX_SHORT + ONRP_NET_TX_LONG)
#define ONRP_NET_RX_BUFS   (ONRP_NET_RX_SHORT + ONRP_NET_RX_LONG)
/* The longest message this firmware sends / takes. */
#define ONRP_NET_TX_MAX (ONRP_NET_TX_LONG != 0U ? ONRP_NET_SDU_MAX : ONRP_NET_SDU_SHORT)
#define ONRP_NET_RX_MAX (ONRP_NET_RX_LONG != 0U ? ONRP_NET_SDU_MAX : ONRP_NET_SDU_SHORT)
#define ONRP_NET_EP_MAX   18U
/* CVG flows (6.1: one per peer CVG entity and endpoint) with sequence
 * numbers; the least recently used one is forgotten when full
 * (Kconfig.net). */
#define ONRP_NET_FLOW_MAX ((unsigned int)CONFIG_ONRP_NET_FLOW_MAX)

/* A router's DLC SDUs waiting for their link, and the longest one
 * (= ONRP_MAC_SDU_MAX, the MAC's; checked in net_fwd.c). */
#define ONRP_NET_FWD_BUFS 8U
#define ONRP_NET_REG_MAX  ((unsigned int)CONFIG_ONRP_NET_REG_MAX)
#define ONRP_NET_FWD_LEN  224U
/* Rule L1 (doc/architecture.org), 4: an uplink whose Hop-count reached
 * this is dropped when its source set no Hop-limit (impl.: 254 / 8 + 1,
 * the deepest tree a route cost allows, doc/stack/mesh.org). */
#define ONRP_NET_HOP_LIMIT 32U
/* onrp_net_on_mac_data(): a child's uplink, gone on towards the sink. */
#define ONRP_NET_FORWARDED 1
/* ARQ Feedback owed to peers (QoS 1), until a TX buffer takes each. */
#define ONRP_NET_FB_MAX    4U
/* The sink's SDUs to all waiting in its broadcast window (as the MAC's
 * queue, ONRP_MAC_WIN_QUEUE). */
#define ONRP_NET_ALL_Q     4U

#endif /* ONRP_NET_SIZES_H_ */
