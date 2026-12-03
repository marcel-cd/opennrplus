// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service (4.3c, doc/stack/dlc.md): application data over
 * the MAC through the DLC and the CVG of TS 103 636-5 V2.2.1, set as the
 * access profile TS 103 874-2 (clauses 8, 9) sets them — implementation
 * choice W1 (doc/architecture.md):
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
 *    011 (selective flooding; with routers, plan 4.5, Selective Source
 *    Routing 100 comes first and this is its fallback, D1), the RD's
 *    Long RD ID as destination.
 *  - Segmentation is in the CVG, end to end: a payload of up to
 *    ONRP_NET_SDU_MAX octets is cut to what the link's MAC SDU carries
 *    (onrp_mac_data_max()), a segment per DLC SDU, so a router forwards
 *    a segment as it is (4.5). Reassembly by (source, endpoint, CVG
 *    sequence number); an incomplete SDU goes after cvg.rx_discard_ms.
 *  - The DLC repeats (5.2.6): one DLC PDU per link in the MAC at a time;
 *    one the MAC gives up (HARQ) is sent again with the same DLC
 *    sequence number until dlc.tx_discard_ms (TX_SDU_discard_timer,
 *    5.2.7.2) is over, then the CVG SDU is lost.
 *  - Duplicate Removal (6.2.5) on every endpoint: a complete SDU by its
 *    sequence number, a segment by sequence number and offset.
 *  - Received: delivered when it is for us — the backend at the sink, our
 *    own Long RD ID elsewhere — on an endpoint we serve. No forwarding
 *    yet (4.5).
 *  - A join link (a pledge without MAC security, 4.3b;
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

/* The largest CVG SDU (application payload) segmented or reassembled;
 * the buffers below are of this size. TS 103 874-2 9.2.6 asks for 1 500.
 * SDUs waiting to be sent / being reassembled, all peers together. The
 * settings file's (plan 4.10, Kconfig.conf). */
#define ONRP_NET_SDU_MAX ((unsigned int)CONFIG_ONRP_NET_SDU_MAX)
#define ONRP_NET_TX_BUFS ((unsigned int)CONFIG_ONRP_NET_TX_BUFS)
#define ONRP_NET_RX_BUFS ((unsigned int)CONFIG_ONRP_NET_RX_BUFS)
#define ONRP_NET_EP_MAX   8U
/* CVG flows (6.1: one per peer CVG entity and endpoint) with sequence
 * numbers; the least recently used one is forgotten when full. */
#define ONRP_NET_FLOW_MAX 40U

/* An endpoint served: CVG service type 2 with Duplicate Removal on all. */
struct onrp_net_ep {
	uint16_t ep;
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
};

void onrp_net_cfg_defaults(struct onrp_net_cfg *cfg);

struct onrp_net_stats {
	uint32_t in;         /* SDUs delivered */
	uint32_t out;        /* SDUs sent completely (every segment delivered) */
	uint32_t pdu_out;    /* DLC PDUs handed to the MAC (first transmissions) */
	uint32_t retx;       /* DLC PDUs handed to the MAC again (5.2.6) */
	uint32_t seg_in;     /* CVG PDUs received that were segments */
	uint32_t unknown_ep; /* dropped: an endpoint we do not serve (6.2.4.2) */
	uint32_t too_long;   /* refused / dropped: longer than ONRP_NET_SDU_MAX */
	uint32_t bad_hdr;    /* dropped: DLC / routing / CVG header unusable */
	uint32_t not_ours;   /* dropped: not for us, or a source the link cannot have */
	uint32_t dup;        /* dropped: an SDU or segment already received (6.2.5) */
	uint32_t discarded;  /* incomplete SDUs dropped: discard timer, no RX buffer */
	uint32_t join_only;  /* dropped / refused: not the CoJP endpoint on a join link */
	uint32_t expired;    /* SDUs given up: dlc.tx_discard_ms over */
	uint32_t lost;       /* SDUs given up in all (expired, link gone, refused) */
};

/* A CVG flow: the far end (the backend at a PT, a child at the sink), an
 * endpoint, its sequence numbers. */
struct onrp_net_flow {
	uint32_t peer;
	uint16_t ep;
	bool used;
	bool rx_valid;
	uint16_t tx_sn;   /* the next one we send */
	uint16_t rx_top;  /* the highest one received */
	uint32_t rx_seen; /* bit i: rx_top - i received */
	uint32_t used_at; /* for the eviction */
};

/* A CVG SDU on its way out, DLC PDU by DLC PDU. */
struct onrp_net_txq {
	bool used;
	bool pdu_live;       /* a DLC SDU is formed: dlc_sn, pdu_since_us hold */
	uint32_t peer;       /* the link: the MAC peer (next hop) */
	uint32_t dst;        /* routing destination */
	uint32_t handle;     /* ours, returned by onrp_net_send() */
	uint32_t mac_handle; /* the PDU in the MAC, 0 none */
	uint16_t ep;
	uint16_t cvg_sn;     /* the SDU's CVG sequence number (every segment) */
	uint16_t dlc_sn;     /* the DLC SDU now on its way */
	uint16_t len;
	uint16_t off;        /* sent and delivered so far */
	uint16_t next;       /* ... once the PDU in the MAC is */
	uint8_t segs;        /* DLC SDUs formed */
	uint8_t retx;        /* PDUs sent again */
	uint64_t in_us;      /* when the SDU came (the Delay field) */
	uint64_t pdu_since_us; /* when the DLC SDU was formed (5.2.7.2) */
	uint8_t sdu[ONRP_NET_SDU_MAX];
};

/* A CVG SDU coming in, segment by segment. */
struct onrp_net_rxq {
	bool used;
	uint32_t src;      /* the flow: routing source, endpoint */
	uint16_t ep;
	uint16_t sn;       /* CVG sequence number */
	uint16_t total;    /* known once the last segment came; 0 before */
	uint16_t got;      /* octets received */
	uint8_t segs;      /* segments taken */
	uint32_t since_ms; /* the first segment (cvg.rx_discard_ms) */
	uint8_t seen[(ONRP_NET_SDU_MAX + 7U) / 8U]; /* bit per octet received */
	uint8_t sdu[ONRP_NET_SDU_MAX];
};

struct onrp_net {
	uint32_t long_id; /* own Long RD ID */
	bool sink;        /* the FT with the backend connection (5.2.8.2) */
	struct onrp_net_cfg cfg;
	struct onrp_net_ep ep[ONRP_NET_EP_MAX]; /* the endpoints served */
	uint8_t n_ep;
	uint16_t sn_seed; /* the first CVG sequence number of a new flow */
	uint16_t dlc_sn;  /* the next DLC sequence number (all links, impl.) */
	uint32_t clock;
	uint32_t tx_seq;
	struct onrp_net_flow flow[ONRP_NET_FLOW_MAX];
	struct onrp_net_txq tx[ONRP_NET_TX_BUFS];
	struct onrp_net_rxq rx[ONRP_NET_RX_BUFS];
	struct onrp_net_stats stats;
};

/* A received SDU for us. */
struct onrp_net_rx {
	uint32_t peer;    /* the MAC peer it came from */
	uint32_t src;     /* routing header source (0xFFFFFFFE: the backend) */
	uint32_t dst;     /* routing header destination */
	uint16_t ep;
	bool has_sn;      /* CVG service types 1-4: the sequence number */
	uint16_t sn;
	uint8_t segs;     /* CVG segments it came in (1: complete) */
	struct onrp_dlc_route route; /* of the PDU that completed it */
	int16_t rssi_2;   /* 0.5 dBm (from the MAC; the last segment's) */
	const uint8_t *data; /* the payload: into the input or a reassembly
			      * buffer, valid until the next call */
	size_t len;
};

/* An SDU of ours done (onrp_net_on_mac_tx()). */
struct onrp_net_tx {
	uint32_t handle;
	uint32_t dst;
	bool delivered;   /* every segment ACKed (HARQ); false: lost */
	bool expired;     /* lost because dlc.tx_discard_ms was over */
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
/* A new association with `peer` (a new CVG entity, 6.1; the link's DLC
 * state): its flows, SDUs on the way out and coming in are forgotten.
 * The backend address names a PT's flows with its sink. */
void onrp_net_peer_reset(struct onrp_net *n, uint32_t peer);

/* Routing header + CVG octets in front of the payload of a complete SDU
 * to `dst` (ONRP_MAC_LONG_ID_BACKEND: uplink) on `ep`; 0 if we cannot
 * send there. A later segment takes 2 more (the offset). */
size_t onrp_net_overhead(const struct onrp_net *n, uint32_t dst, uint16_t ep);
/* The largest payload: ONRP_NET_SDU_MAX (0 if we cannot send there). */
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
 * -EHOSTUNREACH not for us (no forwarding, 4.5), or (at the sink) a
 * source other than the peer; -ENOBUFS no reassembly buffer. Counted. */
int onrp_net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		uint32_t now_ms, struct onrp_net_rx *out);
/* The same for a MAC SDU that came over a join link: -EPERM (counted)
 * unless it is on the CoJP endpoint. */
int onrp_net_rx_join(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		     uint32_t now_ms, struct onrp_net_rx *out);

/* ---- On the MAC core (net_mac.c) ------------------------------------------------- */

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
/* onrp_net_rx() — over a join link onrp_net_rx_join() — on an
 * ONRP_MAC_IND_DATA (from the indication). */
int onrp_net_on_mac_data(struct onrp_net *n, struct onrp_mac *mac,
			 const struct onrp_mac_data_rx *d, struct onrp_net_rx *out);
/* An ONRP_MAC_IND_DATA_TX (from the indication): the next segment, or
 * the same PDU again (5.2.6), into the MAC. 1 and *done when an SDU of
 * ours is finished, else 0. */
int onrp_net_on_mac_tx(struct onrp_net *n, struct onrp_mac *mac,
		       const struct onrp_mac_data_tx *t, struct onrp_net_tx *done);
/* A payload of this size fits one MAC SDU now (no segmentation). */
size_t onrp_net_send_one_max(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
			     uint16_t ep);

/* ---- Text (net_fmt.c) -------------------------------------------------------------- */

/* "from 0x… on endpoint 0x1c6e (application) #7, 5 octets, RSSI …: "hello""
 * — printable text quoted, else hex. */
int onrp_net_rx_format(const struct onrp_net_rx *rx, char *buf, size_t cap);
/* "DLC/CVG: in …, out …, PDUs out … (+… again), segments in …, …" */
int onrp_net_stats_format(const struct onrp_net_stats *s, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NET_H_ */
