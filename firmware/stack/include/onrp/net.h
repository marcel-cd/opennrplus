// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service (doc/stack/dlc.org): application data over
 * the MAC through the DLC and the CVG of TS 103 636-5 V2.2.1, set as the
 * access profile TS 103 874-2 (clauses 8, 9) sets them — implementation
 * choice W1 (doc/architecture.org):
 *
 *   MAC SDU = DLC header, service type 2 (2; 5.2.3, 5.3.3.1): SI 00, a
 *             complete DLC SDU, the DLC sequence number
 *           + routing header (11 at single hop; 5.3.4) with the
 *             Hop-count and the Delay field
 *           + CVG PDU: one Data EP IE (6; 6.3.5) with a length, the
 *             endpoint, SI and the flow's sequence number — a complete
 *             CVG SDU, or a segment of it (2 more for the offset;
 *             service type 2, 6.2.2.4, 6.2.7)
 *           + payload
 *
 *  - Uplink (any RD to the backend, 5.2.8.2): Dest_Add 010, routing type
 *    000, the own Long RD ID as source.
 *  - Downlink (the sink to an RD, 5.2.8.3): Dest_Add 011, routing type
 *    011 (selective flooding; with routers, Selective Source
 *    Routing 100 comes first and this is its fallback, D1), the RD's
 *    Long RD ID as destination.
 *  - Segmentation is in the CVG, end to end: a payload of up to
 *    ONRP_NET_SDU_MAX octets is cut to what the link's MAC SDU carries
 *    (onrp_mac_data_max()), a segment per DLC SDU, so a router forwards
 *    a segment as it is. Reassembly by (source, endpoint, CVG
 *    sequence number); an incomplete SDU goes after cvg.rx_discard_ms.
 *  - The DLC repeats (5.2.6): one DLC PDU per link in the MAC at a time;
 *    one the MAC gives up (HARQ) is sent again with the same DLC
 *    sequence number until dlc.tx_discard_ms (TX_SDU_discard_timer,
 *    5.2.7.2) is over, then the CVG SDU is lost.
 *  - Duplicate Removal (6.2.5) on every endpoint: a complete SDU by its
 *    sequence number, a segment by sequence number and offset.
 *  - Received: delivered when it is for us — the backend at the sink, our
 *    own Long RD ID elsewhere — on an endpoint we serve. A router
 *    (onrp_net_router_set()) sends its children's uplinks on to its
 *    parent as they are (5.2.8.2): the routing header with Hop-count + 1
 *    and its time in the Delay field, a DLC header of the new link; the
 *    sink takes a source other than the link's peer from a child that
 *    routes (onrp_mac_child_routes()). Downlink over routers: D1.
 *  - Hop by hop: CDD (0x8004, 0x8005) and the update (0x8007) go
 *    to a neighbour only — the parent or a child — with routing type 101
 *    (5.2.8.4.1): Dest_Add 000, Hop-limit 1, Hop-count 1, the DLC
 *    sequence number; taken only from that neighbour, for us. Send them
 *    with onrp_net_send(), dst the neighbour's Long RD ID.
 *  - A join link (a pledge without MAC security;
 *    onrp_mac_link_pledge()) carries the CoJP endpoint only, both ways:
 *    nothing on it is authenticated by the MAC, the join protocol
 *    protects itself (OSCORE).
 *
 * Plain C, one instance per MAC, not thread-safe: call it where the MAC
 * is called (the Zephyr shell's lock; the MAC indications).
 */

#ifndef ONRP_NET_H_
#define ONRP_NET_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/cvg.h>
#include <onrp/dlc.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_mac;
struct onrp_mac_data_rx;
struct onrp_mac_data_tx;
struct onrp_mac_win_tx;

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
 * numbers; the least recently used one is forgotten when full. */
#define ONRP_NET_FLOW_MAX 40U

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

/* An endpoint served: CVG service type 2 with Duplicate Removal — or,
 * arq, service type 4: QoS 1 (rule Q1, net_arq.c). A flow has one type
 * (-5 6.2.2), so QoS 1 has endpoints of its own; which, both ends know
 * (impl.: a system configuration, as 6.2.9.1 and 6.2.11 allow for the
 * window and the lifetime; no TX Services Config IE). */
struct onrp_net_ep {
	uint16_t ep;
	bool arq;
};

/* Options (C2: defaults here, values from the network configuration). */
struct onrp_net_cfg {
	/* routing.hop_count / routing.delay: the Hop-count and the Delay
	 * field in the routing headers we form (5.3.4; 1 and 4 octets).
	 * Default on (TS 103 874-2 Table 8.3.3-1). */
	bool hop_count;
	bool delay;
	/* dlc.tx_discard_ms: TX_SDU_discard_timer (5.2.7.2), from the first
	 * transmission of a DLC SDU; a PDU the MAC gave up is sent again
	 * until then. The spec has no default; Table 5.3.3.2-2 ends at 60 s. */
	uint32_t tx_discard_ms;
	/* cvg.rx_discard_ms: an incomplete CVG SDU is dropped this long
	 * after its first segment (impl.: 6.2.8 names no limit). */
	uint32_t rx_discard_ms;
	/* cvg.arq_retry_ms: a QoS 1 SDU the far end has not confirmed is
	 * sent again after this, doubling (impl.: 6.2.10 names the feedback
	 * that asks for it; none at all is what a lost SDU looks like end
	 * to end). cvg.arq_life_ms: CVG_TX_discard_timer (6.2.11). */
	uint32_t arq_retry_ms;
	uint32_t arq_life_ms;
};

void onrp_net_cfg_defaults(struct onrp_net_cfg *cfg);

#include <onrp/net_state.h>

/* A received SDU for us. */
struct onrp_net_rx {
	uint32_t peer;    /* the MAC peer it came from */
	uint32_t src;     /* routing header source (0xFFFFFFFE: the backend) */
	uint32_t dst;     /* routing header destination (0xFFFFFFFF: to all) */
	uint16_t ep;
	bool has_sn;      /* CVG service types 1-4: the sequence number */
	uint16_t sn;
	uint8_t segs;     /* CVG segments it came in (1: complete) */
	struct onrp_dlc_route route; /* of the PDU that completed it */
	int16_t rssi_2;   /* 0.5 dBm (from the MAC; the last segment's) */
	int16_t snr;      /* 0.25 dB, and the sender's TX power: the same block's */
	int8_t tx_power_dbm;
	/* The time it was on its way, µs: the Delay field of the PDU that
	 * completed it (5.3.4: every node's time with it, the wait for its
	 * links' occurrences as estimated) and the last hop's HARQ
	 * retransmissions. has_delay false: its source sent no Delay field,
	 * or it came to all (not measured). */
	bool has_delay;
	uint32_t delay_us;
	const uint8_t *data; /* the payload: into the input or a reassembly
			      * buffer, valid until the next call */
	size_t len;
};

/* An SDU of ours done (onrp_net_on_mac_tx()). */
struct onrp_net_tx {
	uint32_t handle;
	uint32_t dst;
	bool delivered;   /* every segment ACKed (HARQ); QoS 1: the far end's CVG
			   * confirmed it (ARQ Feedback); false: lost */
	bool expired;     /* lost because dlc.tx_discard_ms was over (QoS 1:
			   * cvg.arq_life_ms) */
	bool arq;         /* QoS 1 */
	uint8_t segs;
	uint8_t retx;     /* DLC PDUs sent again */
};

/* Set up: own Long RD ID, sink or not, the endpoints served (up to
 * ONRP_NET_EP_MAX), cfg NULL = the defaults.
 * Everything else cleared. */
void onrp_net_init(struct onrp_net *n, uint32_t long_id, bool sink,
		   const struct onrp_net_ep *eps, size_t n_eps, const struct onrp_net_cfg *cfg);
void onrp_net_cfg_set(struct onrp_net *n, const struct onrp_net_cfg *cfg);
/* The endpoint's entry, or NULL if not served. */
const struct onrp_net_ep *onrp_net_ep_find(const struct onrp_net *n, uint16_t ep);

/* The first CVG sequence number of every new flow (12 bits used): random
 * at start, so a peer that restarted does not look like a duplicate. */
void onrp_net_sn_seed(struct onrp_net *n, uint32_t seed);
/* A new association with `peer` (the link's DLC state): SDUs on the way
 * out are forgotten; what it sent us too when it started its flows anew
 * (`kept` false: a new CVG entity, 6.1). A peer that kept them (its Setup
 * Cause: after a lost link, a move, a channel change) sends again what we
 * may have had: its numbers keep telling a repeat (6.2.5). The backend
 * address names a PT's flows with its sink. */
void onrp_net_peer_reset(struct onrp_net *n, uint32_t peer, bool kept);

/* Routing header + CVG octets in front of the payload of a complete SDU
 * to `dst` (ONRP_MAC_LONG_ID_BACKEND: uplink) on `ep`; 0 if we cannot
 * send there. A later segment takes 2 more (the offset). */
size_t onrp_net_overhead(const struct onrp_net *n, uint32_t dst, uint16_t ep);
/* The largest payload: ONRP_NET_TX_MAX (0 if we cannot send there). */
size_t onrp_net_payload_max(const struct onrp_net *n, uint32_t dst, uint16_t ep);
/* ... that still fits one MAC SDU of `mac_max` octets (no segmentation). */
size_t onrp_net_one_pdu_max(const struct onrp_net *n, uint32_t dst, uint16_t ep,
			    size_t mac_max);
/* The payload octets a later segment (with the offset) carries in a MAC
 * SDU of `mac_max` octets; 0: a longer payload cannot be sent there. */
size_t onrp_net_seg_max(const struct onrp_net *n, uint32_t dst, uint16_t ep, size_t mac_max);

/* One DLC PDU (5.2.3.1, 6.2.7): the payload `sdu` for `dst` on `ep` from
 * `off` on — all of it (SI 00), or the segment that fits `mac_max`
 * octets with the headers — as a complete DLC SDU with DLC sequence
 * number dlc_sn, CVG sequence number cvg_sn and delay_us in the Delay
 * field. Octets written (at most mac_max and cap), *taken the payload
 * octets in it; -EINVAL (dst not reachable from here: a downlink needs
 * the sink, a unicast Long RD ID), -ENOENT an endpoint not served,
 * -EMSGSIZE not one octet of payload fits. */
int onrp_net_pdu_build(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t cvg_sn,
		       uint16_t dlc_sn, uint32_t delay_us, const uint8_t *sdu, size_t len,
		       size_t off, size_t mac_max, uint8_t *out, size_t cap, size_t *taken);

/* Take a received MAC SDU from `peer` at `now_ms`. 0 and *out: an SDU
 * for us; -EINPROGRESS a segment taken, the SDU not complete yet;
 * -ENOENT an endpoint we do not serve; -EALREADY a duplicate (6.2.5);
 * -EBADMSG / -EMSGSIZE / -ENOTSUP headers we cannot use (-ENOTSUP also a
 * DLC segment: service type 2 takes complete DLC SDUs, 5.2.3.2);
 * -EHOSTUNREACH not for us (no forwarding), or (at the sink) a
 * source other than the peer; -ENOBUFS no reassembly buffer. Counted. */
int onrp_net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		uint32_t now_ms, struct onrp_net_rx *out);
/* The same for a MAC SDU that came over a join link: -EPERM (counted)
 * unless it is on the CoJP endpoint. */
int onrp_net_rx_join(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		     uint32_t now_ms, struct onrp_net_rx *out);

/* ---- On the MAC core (net_mac.c) ------------------------------------------------- */

/* A router: `up` its PT (its own SDUs and what it forwards go
 * there; pass it to onrp_net_send()), `down` its FT. A child's uplink from
 * `down` then goes on in onrp_net_on_mac_data(), which returns
 * ONRP_NET_FORWARDED (or < 0: dropped, counted). Not at the sink. */
void onrp_net_router_set(struct onrp_net *n, struct onrp_mac *up, struct onrp_mac *down);

/* Queue a payload to `dst` on `ep` (the flow's next CVG sequence number),
 * the first DLC PDU into the MAC now if the link is free. Our handle
 * (>= 1, in onrp_net_on_mac_tx()), or -EPERM not the CoJP endpoint over a
 * join link, -EMSGSIZE longer than
 * onrp_net_payload_max() or than one PDU where the MAC SDU has no room
 * for a later segment (onrp_net_seg_max() 0), -ENOBUFS no TX buffer, -EAGAIN the MAC refuses
 * (not associated / no such child), -EINVAL dst not reachable from here,
 * -ENOENT an endpoint not served. PT: dst must be the backend. */
int onrp_net_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		  const uint8_t *payload, size_t len);
/* As onrp_net_send(), the payload `pre` and then `payload` (a header of
 * the caller's in front, copied together: no buffer of the caller's). */
int onrp_net_send_pre(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		      const uint8_t *pre, size_t pre_len, const uint8_t *payload, size_t len);
/* onrp_net_rx() — over a join link onrp_net_rx_join() — on an
 * ONRP_MAC_IND_DATA (from the indication). */
int onrp_net_on_mac_data(struct onrp_net *n, struct onrp_mac *mac,
			 const struct onrp_mac_data_rx *d, struct onrp_net_rx *out);
/* An ONRP_MAC_IND_DATA_TX (from the indication): the next segment, or
 * the same PDU again (5.2.6), into the MAC. 1 and *done when an SDU of
 * ours is finished, else 0. */
int onrp_net_on_mac_tx(struct onrp_net *n, struct onrp_mac *mac,
		       const struct onrp_mac_data_tx *t, struct onrp_net_tx *done);
/* An ONRP_MAC_IND_ASSOC of a PT, accepted: what waited for a parent —
 * its own SDUs, a router's (`up`) forwarded ones (rule H1) — goes
 * now. */
void onrp_net_on_mac_assoc(struct onrp_net *n, struct onrp_mac *mac);
/* As onrp_net_send(), for a message that says the latest of something
 * (the CDD content, -5 C.2.3.1): one to dst on ep still waiting takes the
 * new content instead of a second queued behind it; its handle then. One
 * on its way already: -EBUSY — the caller sends the new content once that
 * one is done (a far end that sleeps hears no beacons and may not ask for
 * the newer: bench 2026-12-09, the update's install never reached a
 * low-power node). An FT's far end holds all but two of the send buffers
 * at most (impl.): -ENOBUFS beyond, for that one only. */
int onrp_net_send_latest(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
			 const uint8_t *payload, size_t len);
/* The sink has a way to dst: a child of its own or a node registered
 * under it (D1). */
bool onrp_net_reaches(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst);
/* A QoS 1 message waiting as handle (sent through mac): given up
 * `left_ms` from now if that is sooner than its own life (a message whose
 * life began before it came here: node to node, rule D2). */
void onrp_net_life_left(struct onrp_net *n, const struct onrp_mac *mac, int handle,
			uint32_t left_ms);
/* A handle of the same numbers for something the caller sends in several
 * messages (a message to all, node_all.c): no message of ours gets it. */
int onrp_net_handle_new(struct onrp_net *n);
/* The message sent as handle still waits in a send buffer (not delivered,
 * not given up yet). */
bool onrp_net_pending(const struct onrp_net *n, int handle);
/* A join starts: the messages that wait here were for the network the node
 * had; its link is plain and carries the join only (rule J1). They are
 * given up — a QoS 1 one reported by onrp_net_arq_poll(), not delivered. */
void onrp_net_give_up(struct onrp_net *n);
/* The MAC was stopped (onrp_mac_stop()): it reports nothing more of what
 * it had queued. Those SDUs are taken back as when flushed and go again
 * once it runs, within their lifetime — the node calls this at every
 * stop of an instance. */
void onrp_net_on_mac_stop(struct onrp_net *n, const struct onrp_mac *mac);
/* An ONRP_MAC_IND_SOURCE_ROUTING of a PT: its Route Register to the
 * backend (-5 5.2.9.3, rule D1; net_route.c). */
struct onrp_mac_sr_ind;
void onrp_net_on_mac_sr(struct onrp_net *n, struct onrp_mac *mac,
			const struct onrp_mac_sr_ind *ind);
/* QoS 1 (net_arq.c): what is due now — SDUs sent again, feedback owed —
 * and the next SDU that is finished into *done (1; 0: none: call until
 * then). After every indication of the MAC, and when the time
 * onrp_net_arq_due_us() gave has come (the MAC's clock in µs; 0: nothing
 * waits). */
int onrp_net_arq_poll(struct onrp_net *n, struct onrp_net_tx *done);
uint64_t onrp_net_arq_due_us(const struct onrp_net *n);
/* A payload of this size fits one MAC SDU now (no segmentation). */
size_t onrp_net_send_one_max(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
			     uint16_t ep);
/* The update's TBs (net_one.c): one complete SDU hop by hop to
 * the neighbour dst on ep, built in place. Head: where its payload goes in
 * the buffer (0: not hop by hop / not served). Finish: the payload of len
 * octets is at buf + head; the headers in front, the flow's next CVG and
 * the next DLC sequence number — the MAC SDU's length, or < 0. Not sent
 * again by the DLC if lost (the caller's own repeat). */
size_t onrp_net_one_head(const struct onrp_net *n, uint32_t dst, uint16_t ep);
int onrp_net_one_finish(struct onrp_net *n, uint32_t dst, uint16_t ep, uint8_t *buf, size_t cap,
			size_t len);

/* ---- To all: the broadcast window (rule M1; net_bcast.c) ---------------- */

/* The sink: a payload to every node, sent once per hop — routing type 011
 * with Dest_Add 100 (backend to broadcast, both addresses left out, -5
 * Table 5.3.4-1), the Hop-count; DLC service type 0 (5.2.3: no repeat, no
 * ARQ); CVG service type 2 on a flow of its own (Duplicate Removal,
 * 6.2.5), one PDU, no segments — into the broadcast window of `mac`, its
 * FT (<onrp/mac/win.h>). A handle (>= 1, onrp_net_on_mac_win_tx()), or
 * -EINVAL not the sink, -ENOENT an endpoint not served, -ENOTSUP a QoS 1
 * endpoint, -EMSGSIZE longer than onrp_net_send_all_max(), -EAGAIN no
 * window open, -ENOBUFS its queue full. Received: delivered on the
 * endpoint with dst 0xFFFFFFFF; a router whose own window is open passes
 * it on into it once (Hop-count + 1). */
int onrp_net_send_all(struct onrp_net *n, struct onrp_mac *mac, uint16_t ep,
		      const uint8_t *payload, size_t len);
size_t onrp_net_send_all_max(const struct onrp_net *n, const struct onrp_mac *mac, uint16_t ep);
/* Any FT (the gateway, a router): a payload to its own children only,
 * once — routing type 101 (hop-limited flooding, -5 5.2.8.4.1) with
 * Hop-limit 1, Dest_Add 001 (to broadcast, this node the source); DLC
 * service type 0, CVG service type 2, one PDU — into the broadcast window
 * of `mac`, its FT (net_cell.c; the update's pass). 1 taken (the stack's
 * own: onrp_net_on_mac_win_tx() reports nothing of it), or the errors of
 * onrp_net_send_all() but -EINVAL for the sink only. Received from the
 * parent's window: delivered with src the parent, dst 0xFFFFFFFF; passed
 * on by none. */
int onrp_net_send_cell(struct onrp_net *n, struct onrp_mac *mac, uint16_t ep,
		       const uint8_t *payload, size_t len);
size_t onrp_net_send_cell_max(const struct onrp_net *n, const struct onrp_mac *mac, uint16_t ep);
/* An ONRP_MAC_IND_WIN_TX: 1 and *done (delivered: it went out) when it
 * was one of onrp_net_send_all(); 0 else (a router's passed on). */
int onrp_net_on_mac_win_tx(struct onrp_net *n, const struct onrp_mac_win_tx *t,
			   struct onrp_net_tx *done);

/* ---- Text (net_fmt.c) -------------------------------------------------------------- */

/* "from 0x… on endpoint 0x1c6e (application) #7, 5 octets, RSSI …: "hello""
 * — printable text quoted, else hex. */
int onrp_net_rx_format(const struct onrp_net_rx *rx, char *buf, size_t cap);
/* "DLC/CVG: in …, out …, PDUs out … (+… again), segments in …, …" */
int onrp_net_stats_format(const struct onrp_net_stats *s, char *buf, size_t cap);
/* Send buffer i: "i: data 12 to 0x… via 0x…, endpoint …, 40 of 120 octets
 * out (256-octet buffer), 1 PDU(s), 0 again, a PDU in the MAC, came 300 ms
 * ago"; 0 (nothing written) when it is free, -ENOENT past the last. */
int onrp_net_tx_format(const struct onrp_net *n, unsigned int i, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NET_H_ */
