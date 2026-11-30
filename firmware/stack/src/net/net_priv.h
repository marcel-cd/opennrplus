// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the data service (<onrp/net.h>), shared by its files.
 * Not an API.
 *
 *   net.c       routing service, CVG by endpoint, what comes in
 *   net_seg.c   CVG service type 2: one DLC PDU out, reassembly in
 *   net_flow.c  CVG flows: sequence numbers out, duplicate removal in
 *   net_mac.c   on the MAC core: DLC service type 2, PDU by PDU, again
 *               when the MAC gave one up
 *   net_fmt.c   text
 */

#ifndef ONRP_NET_PRIV_H_
#define ONRP_NET_PRIV_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/net.h>

#define NET_LONG_ID_NONE      0x00000000U /* TS 103 636-4 Table 4.2.3.2-1 */
#define NET_LONG_ID_BACKEND   0xFFFFFFFEU
#define NET_LONG_ID_BROADCAST 0xFFFFFFFFU

/* The flow with `peer` on `ep`, made if new (the least recently used
 * one gives way). Never NULL. */
struct onrp_net_flow *net_flow(struct onrp_net *n, uint32_t peer, uint16_t ep);

/* 6.2.5: sn of the flow already received in the current cycle? Records it
 * if not. */
bool net_flow_rx_dup(struct onrp_net_flow *f, uint16_t sn);

/* ... without recording: was sn (a complete SDU) received already? */
bool net_flow_rx_seen(const struct onrp_net_flow *f, uint16_t sn);

/* The routing header for an SDU to dst on ep (5.2.8.2 / 5.2.8.3), the
 * Delay field set by the caller. 0, -EINVAL not reachable from here. */
int net_route_for(const struct onrp_net *n, uint32_t dst, uint16_t ep, struct onrp_dlc_route *r);

/* 6.2.8: a received segment of the flow (src, c->ep) into its reassembly
 * buffer (buffers older than cvg.rx_discard_ms dropped first). 0 and
 * *sdu / *len / *segs: the SDU is complete (in the buffer, valid until
 * the next call); -EINPROGRESS taken, not complete; -EALREADY every
 * octet of it was there (6.2.5); -ENOBUFS no buffer free; -EMSGSIZE past
 * ONRP_NET_SDU_MAX; -EBADMSG inconsistent. */
int net_reasm(struct onrp_net *n, uint32_t src, const struct onrp_cvg_sdu *c, uint32_t now_ms,
	      const uint8_t **sdu, size_t *len, uint8_t *segs);

#endif /* ONRP_NET_PRIV_H_ */
