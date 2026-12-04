// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_data — the gateway radio as the sink of the DLC routing service and
 * the backend side of the CVG (4.3a, <onrp/net.h>, doc/stack/dlc.org):
 *
 *  - Uplink: data from a child addressed to the backend on an endpoint
 *    the host handles (application, CoJP, CoJP management, CoJP relay)
 *    goes to the host as an `M` frame — EUI-64 (fleet table, else the
 *    pseudo EUI-64), endpoint, payload (doc/gateway/host-link.org).
 *    Anything else is dropped and counted (`mac status`).
 *  - Downlink: a `D` frame from the host, or `mac send` on the shell,
 *    goes to the child by Long RD ID through DLC + CVG, in CVG segments
 *    when longer than one DL carries (173 octets of application payload
 *    at MCS3 with 4-subslot parts); up to 256 octets.
 * The MAC side (PHY event thread, MAC lock held) only queues; the host
 * link is served from the tybus thread and the system work queue.
 */

#ifndef GW_DATA_H_
#define GW_DATA_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>

/* Register with the link (before the host's first `D`). */
void gw_data_init(void);

/* The FT starts with this sink Long RD ID (gw_mac.c, the MAC reset and
 * not running yet): a fresh service, the payload limits logged. */
void gw_data_start(struct onrp_mac *mac, uint32_t sink_long_id);
/* A child (re)associated or left: its CVG flows start anew (6.1). */
void gw_data_child(uint32_t long_id);

/* An ONRP_MAC_IND_DATA / _DATA_TX (gw_mac.c, the MAC lock held): data
 * in, the next segment out. */
void gw_data_on_mac_data(struct onrp_mac *mac, const struct onrp_mac_data_rx *d);
void gw_data_on_mac_tx(struct onrp_mac *mac, const struct onrp_mac_data_tx *t);

/* A payload to a child on endpoint `ep`, in CVG segments if longer than
 * one DL. pledge: it is meant for a join link without MAC security (a
 * `P` frame, 4.3b), else for a secured one (`D`). Our handle (>= 1), or
 * -EAGAIN MAC down / no such child, -EPERM the child's link is not of
 * that kind, or not the CoJP endpoint over a join link, -EMSGSIZE longer
 * than *max (the reassembly limit), -ENOBUFS too many waiting, or
 * another negative errno. */
int gw_data_send(uint32_t long_id, uint16_t ep, const uint8_t *data, size_t len, bool pledge,
		 size_t *max);
/* The child is a pledge on a join link (4.3b). */
bool gw_data_is_pledge(uint32_t long_id);

/* The DLC / CVG counters. */
void gw_data_stats(struct onrp_net_stats *out);

#endif /* GW_DATA_H_ */
