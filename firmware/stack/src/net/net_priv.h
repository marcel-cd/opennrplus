// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the data service (<onrp/net.h>), shared by its files.
 * Not an API.
 *
 *   net.c       routing service, CVG by endpoint, what comes in
 *   net_seg.c   CVG service type 2: one DLC PDU out
 *   net_reasm.c ... reassembly in
 *   net_flow.c  CVG flows: sequence numbers out, duplicate removal in
 *   net_mac.c   on the MAC core: DLC service type 2, PDU by PDU, again
 *               when the MAC gave one up
 *   net_send.c  an SDU given to send: checks, its buffer, its flow
 *   net_fwd.c   a router: children's uplinks on to its parent
 *   net_bcast.c to all, through the broadcast windows
 *   net_fmt.c   text
 */

#ifndef ONRP_NET_PRIV_H_
#define ONRP_NET_PRIV_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/dlc.h>
#include <onrp/net.h>

#define NET_LONG_ID_NONE      0x00000000U /* TS 103 636-4 Table 4.2.3.2-1 */
#define NET_LONG_ID_BACKEND   0xFFFFFFFEU
#define NET_LONG_ID_BROADCAST 0xFFFFFFFFU

/* net_rx(): over a join link; from a child that routes; a
 * router's pledge, its join message for the backend to relay. */
#define NET_RX_JOIN   0x01U
#define NET_RX_ROUTER 0x02U
#define NET_RX_RELAY  0x04U

/* An endpoint that goes hop by hop, to a neighbour (routing type 101):
 * CDD's two and the update's (net.c). */
bool net_ep_local(uint16_t ep);
/* We send on / take for ourselves endpoint ep: one the app serves, or at
 * a router the relay's (CoJP to its pledges, the relay endpoint). */
bool net_ep_tx(const struct onrp_net *n, uint16_t ep);
bool net_ep_rx(const struct onrp_net *n, uint16_t ep, uint8_t flags);

/* The relay at a router (net_relay.c): a pledge child's join
 * message up to the backend; an answer for us down to that pledge.
 * ONRP_NET_FORWARDED, -ENOENT not the relay's, < 0 dropped. */
int net_relay_up(struct onrp_net *n, struct onrp_mac *mac, const struct onrp_mac_data_rx *d,
		 uint32_t now_ms);
int net_relay_down(struct onrp_net *n, const struct onrp_net_rx *rx);
int net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len, uint32_t now_ms,
	   uint8_t flags, struct onrp_net_rx *out);

/* A router (net_fwd.c): a child's MAC SDU — ONRP_NET_FORWARDED (queued
 * for the parent), < 0 dropped, -ENOENT not to forward (for us);
 * whatever can go up, into the MAC; one the MAC is done with (1: it was
 * one of these). */
int net_fwd_rx(struct onrp_net *n, const uint8_t *pdu, size_t len, uint64_t now_us);
void net_fwd_room(struct onrp_net *n);
/* net_fwdq.c: a DLC SDU (ext: the chain of IE Type 0110) onto the link
 * mac / peer (0: the parent); every link's next one into the MAC; one
 * the MAC is done with (1: it was one of these). */
int net_fwd_put(struct onrp_net *n, struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu,
		size_t len, bool ext, uint64_t in_us);
void net_fwd_pump(struct onrp_net *n, uint64_t now_us);
/* net_bcast.c (M1): a MAC SDU from the parent's broadcast
 * window — 0 and *out for us, ONRP_NET_FORWARDED only passed on, < 0
 * dropped (counted). */
int net_bcast_rx(struct onrp_net *n, const struct onrp_mac_data_rx *d, struct onrp_net_rx *out);
/* net_cell.c: a MAC SDU of routing type 101 from the parent's window (the
 * routing header and the CVG PDU after the DLC header): 0 and *out, or
 * < 0 (not delivered). */
int net_cell_rx(struct onrp_net *n, const struct onrp_mac_data_rx *d, const uint8_t *route_cvg,
		size_t len, struct onrp_net_rx *out);
/* net_route.c (the sink, D1): a Route Register / Route Error taken (0),
 * else -ENOENT; the path to dst (first hop, Next Hop Address IEs), false:
 * none known. */
int net_route_rx(struct onrp_net *n, struct onrp_mac *mac, const uint8_t *pdu, size_t len);
bool net_route_path(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
		    uint32_t *first, uint32_t *hops, uint8_t *n_hops);
/* net_down.c (a router): a downlink from its parent — on to a child
 * (ONRP_NET_FORWARDED), < 0 dropped, -ENOENT ours or not a downlink. */
int net_down_rx(struct onrp_net *n, const uint8_t *pdu, size_t len, uint64_t now_us);
/* net_dl.c (the sink): the plan for one of its DLC PDUs — the first hop
 * into q->peer, the path or the routers to flood to, the octets the
 * Next Hop Address IEs take (room) — and the PDU made so (the path in,
 * copies to the other routers on its first transmission). */
struct net_dl {
	bool flood;
	size_t room;
	uint8_t n_hops;
	uint32_t hop[ONRP_DLC_NEXT_HOPS_MAX];
	int n_copies;
	uint32_t copy[8];
};
struct onrp_net_txq;
int net_dl_plan(struct onrp_net *n, const struct onrp_mac *mac, struct onrp_net_txq *q,
		struct net_dl *dl);
int net_dl_finish(struct onrp_net *n, struct onrp_mac *mac, const struct net_dl *dl, bool first,
		  uint8_t *pdu, int len, size_t cap);
/* net_mac.c: the MAC's time in µs; every link's next PDU into the MAC
 * (what waits for room or a parent; lifetimes checked). */
struct onrp_mac;
uint64_t net_now_us(const struct onrp_mac *mac);
/* Room for one MAC SDU to peer: of its join link (join), else of a
 * member's link — one that has only a join link counts as not here. */
size_t net_mac_max(const struct onrp_mac *mac, uint32_t peer, bool join);
/* q's first PDU into the MAC, if its link is free and nothing waits there
 * before it: 0, or the MAC's error. */
int net_mac_try(struct onrp_net *n, struct onrp_mac *mac, struct onrp_net_txq *q);
/* The sink: what the MAC holds for its child peer, which left, again by the
 * way the registrations give now. */
void net_mac_recall(struct onrp_net *n, struct onrp_mac *mac, uint32_t peer);
/* dst holds its share of the send buffers: all but two (net_share.c). */
bool net_share_full(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst);
void net_pump(struct onrp_net *n, struct onrp_mac *mac);
int net_fwd_done(struct onrp_net *n, const struct onrp_mac *mac, const struct onrp_mac_data_tx *t,
		 uint64_t now_us);

/* The flow with `peer` on `ep`, made if new (the least recently used
 * one gives way). Never NULL. */
/* QoS 1 (net_arq.c). Where an SDU of a service type 4 flow stands. */
enum net_arq {
	NET_ARQ_NO,
	NET_ARQ_SEND, /* on its way over the link (again) */
	NET_ARQ_WAIT, /* out: waiting for the far end's feedback */
	NET_ARQ_OK,   /* confirmed: onrp_net_arq_poll() reports it */
	NET_ARQ_LOST, /* given up: the same */
};
bool net_ep_arq(const struct onrp_net *n, uint16_t ep);
/* A new SDU on a service type 4 endpoint: its lifetime starts. */
void net_arq_begin(const struct onrp_net *n, struct onrp_net_txq *q, uint64_t now_us);
/* It is through its link, or the link gave it up: waits for the far end. */
void net_arq_wait(struct onrp_net *n, struct onrp_net_txq *q, uint64_t now_us);
/* ARQ signalling from src (a CVG PDU without data, cvg_arq.c). */
void net_arq_in(struct onrp_net *n, uint32_t src, const struct onrp_cvg_arq *a);
/* Feedback owed for the SDU sn of dst's flow; sent by net_arq_flush()
 * over mac, the one the SDU came through. */
void net_arq_owe(struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t sn, bool nack);
void net_arq_flush(struct onrp_net *n, struct onrp_mac *mac);
/* net_mac.c: a CVG PDU of signalling to dst as an SDU of its own (no
 * sequence number of the flow): 0, -ENOBUFS no TX buffer, or the MAC's. */
int net_ctl_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		 const uint8_t *cvg, size_t len);
/* net_seg.c: as onrp_net_pdu_build() with the CVG PDU given. */
int net_pdu_build_raw(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t dlc_sn,
		      uint32_t delay_us, const uint8_t *cvg, size_t len, size_t mac_max,
		      uint8_t *out, size_t cap);
struct onrp_net_flow *net_flow(struct onrp_net *n, uint32_t peer, uint16_t ep);
/* The flow of a join link with `peer` (CoJP): its Long RD ID is a claim
 * only, so it is never the flow of the member with that ID, and all of
 * them together take at most NET_FLOW_JOIN places. */
struct onrp_net_flow *net_flow_join(struct onrp_net *n, uint32_t peer);

/* 6.2.7: the flow's number tx_sn went out: the next SDU one higher. */
void net_flow_sent(struct onrp_net *n, struct onrp_net_flow *f);
/* An SDU (or a segment) of the flow comes now: before the two below. */
void net_flow_rx_at(const struct onrp_net *n, struct onrp_net_flow *f, uint32_t now_ms);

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
 * ONRP_NET_SDU_MAX; -EBADMSG inconsistent. join: it came over a join link
 * — a short message, one per pledge, giving way to the members'. */
int net_reasm(struct onrp_net *n, uint32_t src, const struct onrp_cvg_sdu *c, uint32_t now_ms,
	      bool join, const uint8_t **sdu, size_t *len, uint8_t *segs);

#endif /* ONRP_NET_PRIV_H_ */
