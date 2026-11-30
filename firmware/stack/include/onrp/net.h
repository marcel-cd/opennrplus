// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service (4.3a, doc/stack/dlc.md): application data over
 * the MAC through the DLC and the CVG of TS 103 636-5 V2.2.1 —
 * implementation choice W1 (doc/architecture.md):
 *
 *   DLC SDU = routing header (6 at single hop)      5.3.4
 *           + CVG PDU, by endpoint:
 *               service type 1: Data EP IE (5) with the flow's sequence
 *               number (6.2.2.3, 6.3.5), duplicates removed (6.2.5) —
 *               the application endpoint;
 *               transparent: EP Mux IE (3) + Data Transparent IE (1)
 *               (6.2.3, 6.3.3, 6.3.6) — the CoJP endpoints (CoAP / OSCORE
 *               bring their own message IDs and replay window)
 *           + payload, up to ONRP_NET_SDU_MAX in all
 *   MAC SDU = DLC service type 1 header (2; 4 with the offset) + the SDU
 *             or a segment of it (5.2.2, 5.2.4, 5.3.3.1), cut to what the
 *             next occurrence carries (onrp_mac_data_max())
 *
 *  - Uplink (any RD to the backend, 5.2.8.2): Dest_Add 010, routing type
 *    000, the own Long RD ID as source.
 *  - Downlink (the sink to an RD, 5.2.8.3): Dest_Add 011, routing type
 *    011 (selective flooding; the downlink design D1 decides later
 *    whether 100 source routing replaces it), the RD's Long RD ID as
 *    destination.
 *  - Segmentation is per radio link (hop by hop: a DLC entity per link,
 *    4.2.2; reassembled SDUs go up to the routing service, 5.2.2.2,
 *    5.2.5): one segment per link in the MAC at a time, the next when the
 *    MAC reports it delivered (HARQ ACK, 4.3.3). A segment the MAC gives
 *    up loses the SDU (no DLC ARQ in type 1). Reassembly by (link peer,
 *    DLC sequence number); incomplete SDUs go after dlc.rx_discard_ms
 *    (RX_PDU_discard_timer, 5.2.7.3).
 *  - Received: delivered when it is for us — the backend at the sink, our
 *    own Long RD ID elsewhere — on an endpoint we serve. No forwarding
 *    yet (4.5).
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

/* The largest DLC SDU (routing header + CVG PDU + payload) segmented or
 * reassembled; the buffers below are of this size. */
#ifndef ONRP_NET_SDU_MAX
#define ONRP_NET_SDU_MAX 256U
#endif
/* SDUs waiting to be segmented / being reassembled, all links together. */
#ifndef ONRP_NET_TX_BUFS
#define ONRP_NET_TX_BUFS 4U
#endif
#ifndef ONRP_NET_RX_BUFS
#define ONRP_NET_RX_BUFS 4U
#endif
#define ONRP_NET_EP_MAX   8U
/* CVG flows (6.1: one per peer CVG entity and endpoint) with sequence
 * numbers; the least recently used one is forgotten when full. */
#define ONRP_NET_FLOW_MAX 40U

/* The CVG service of an endpoint (6.2.2). */
enum onrp_net_cvg {
	ONRP_NET_CVG_TRANSPARENT = 0, /* service type 0 */
	ONRP_NET_CVG_SEQ = 1,         /* service type 1 + duplicate removal */
};

struct onrp_net_ep {
	uint16_t ep;
	uint8_t cvg; /* enum onrp_net_cvg */
};

/* Options (C2: defaults here, values from the network configuration). */
struct onrp_net_cfg {
	/* routing.hop_count: the Hop-count field in the routing headers we
	 * form (5.3.4; 1 octet more). Default off: one hop, nothing to count. */
	bool hop_count;
	/* dlc.rx_discard_ms: RX_PDU_discard_timer (5.2.7.3), from the first
	 * segment of an SDU. The spec has no default (Table 5.3.3.2-2 codes
	 * 0.5 ms .. 60 s, infinity); ours fits a battery PT (doc/stack/dlc.md). */
	uint32_t rx_discard_ms;
};

void onrp_net_cfg_defaults(struct onrp_net_cfg *cfg);

struct onrp_net_stats {
	uint32_t in;         /* SDUs delivered */
	uint32_t out;        /* SDUs sent completely (every segment delivered) */
	uint32_t seg_out;    /* DLC PDUs handed to the MAC */
	uint32_t seg_in;     /* DLC PDUs received that were segments */
	uint32_t unknown_ep; /* dropped: an endpoint we do not serve (6.2.4.2) */
	uint32_t too_long;   /* refused / dropped: longer than ONRP_NET_SDU_MAX */
	uint32_t bad_hdr;    /* dropped: DLC / routing / CVG header unusable */
	uint32_t not_ours;   /* dropped: not for us, or a source the link cannot have */
	uint32_t dup;        /* dropped: a CVG sequence number already received (6.2.5) */
	uint32_t discarded;  /* incomplete SDUs dropped: discard timer, no RX buffer */
	uint32_t lost;       /* SDUs given up: a segment the MAC could not deliver */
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

/* A DLC SDU on its way out, segment by segment. */
struct onrp_net_txq {
	bool used;
	bool routed;
	uint32_t peer;       /* the link: the MAC peer (next hop) */
	uint32_t dst;        /* routing destination */
	uint32_t handle;     /* ours, returned by onrp_net_send() */
	uint32_t mac_handle; /* the segment in the MAC, 0 none */
	uint16_t sn;         /* DLC sequence number */
	uint16_t len;
	uint16_t off;        /* sent and delivered so far */
	uint16_t next;       /* ... once the segment in the MAC is */
	uint8_t segs;
	uint8_t sdu[ONRP_NET_SDU_MAX];
};

/* A DLC SDU coming in, segment by segment. */
struct onrp_net_rxq {
	bool used;
	bool routed;
	uint32_t peer;     /* the link */
	uint16_t sn;
	uint16_t total;    /* known once the last segment came; 0 before */
	uint16_t got;      /* octets received */
	uint8_t segs;      /* segments received (duplicates too) */
	uint32_t since_ms; /* the first segment (RX_PDU_discard_timer) */
	uint8_t seen[ONRP_NET_SDU_MAX / 8U]; /* bit per octet received */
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
	uint8_t segs;     /* DLC segments it came in (1: complete) */
	struct onrp_dlc_route route;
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
	uint8_t segs;
};

/* Set up: own Long RD ID, sink or not, the endpoints served (up to
 * ONRP_NET_EP_MAX) and their CVG service, cfg NULL = the defaults.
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

/* Routing header + CVG octets in front of the payload of an SDU to `dst`
 * (ONRP_MAC_LONG_ID_BACKEND: uplink) on `ep`; 0 if we cannot send there. */
size_t onrp_net_overhead(const struct onrp_net *n, uint32_t dst, uint16_t ep);
/* The largest payload: ONRP_NET_SDU_MAX minus the overhead. */
size_t onrp_net_payload_max(const struct onrp_net *n, uint32_t dst, uint16_t ep);
/* ... that still fits one MAC SDU of `mac_max` octets (one segment). */
size_t onrp_net_one_pdu_max(const struct onrp_net *n, uint32_t dst, uint16_t ep,
			    size_t mac_max);

/* The DLC SDU for `dst` on `ep` (CVG sequence number sn if the endpoint
 * numbers them) into out: octets, or -EINVAL (dst not reachable from
 * here: a downlink needs the sink, a unicast Long RD ID), -ENOENT an
 * endpoint not served, -ENOBUFS. */
int onrp_net_sdu_build(const struct onrp_net *n, uint32_t dst, uint16_t ep, uint16_t sn,
		       const uint8_t *payload, size_t len, uint8_t *out, size_t cap);
/* One DLC PDU of service type 1 (5.2.4): the SDU from `off` on, as much
 * as fits `mac_max` octets with its header. Octets written, *taken the
 * SDU octets in it; -EMSGSIZE not even one octet fits, -ENOBUFS, -EINVAL. */
int onrp_net_segment(const uint8_t *sdu, size_t len, size_t off, uint16_t dlc_sn, bool routed,
		     size_t mac_max, uint8_t *out, size_t cap, size_t *taken);

/* Take a received MAC SDU from `peer` at `now_ms`. 0 and *out: an SDU
 * for us; -EINPROGRESS a segment taken, the SDU not complete yet;
 * -ENOENT an endpoint we do not serve; -EALREADY a duplicate (6.2.5);
 * -EBADMSG / -EMSGSIZE / -ENOTSUP headers we cannot use; -EHOSTUNREACH
 * not for us (no forwarding, 4.5), or (at the sink) a source other than
 * the peer; -ENOBUFS no reassembly buffer. Counted. */
int onrp_net_rx(struct onrp_net *n, uint32_t peer, const uint8_t *pdu, size_t len,
		uint32_t now_ms, struct onrp_net_rx *out);

/* ---- On the MAC core (net_mac.c) ------------------------------------------------- */

/* Queue a payload to `dst` on `ep` (the flow's next CVG sequence number),
 * the first segment into the MAC now if the link is free. Our handle
 * (>= 1, in onrp_net_on_mac_tx()), or -EMSGSIZE longer than
 * onrp_net_payload_max(), -ENOBUFS no TX buffer, -EAGAIN the MAC refuses
 * (not associated / no such child), or what onrp_net_sdu_build() returns.
 * PT: dst must be the backend. */
int onrp_net_send(struct onrp_net *n, struct onrp_mac *mac, uint32_t dst, uint16_t ep,
		  const uint8_t *payload, size_t len);
/* onrp_net_rx() on an ONRP_MAC_IND_DATA (from the indication). */
int onrp_net_on_mac_data(struct onrp_net *n, struct onrp_mac *mac,
			 const struct onrp_mac_data_rx *d, struct onrp_net_rx *out);
/* An ONRP_MAC_IND_DATA_TX (from the indication): the next segment into
 * the MAC. 1 and *done when an SDU of ours is finished, else 0. */
int onrp_net_on_mac_tx(struct onrp_net *n, struct onrp_mac *mac,
		       const struct onrp_mac_data_tx *t, struct onrp_net_tx *done);
/* A payload of this size fits one MAC SDU now (no segmentation). */
size_t onrp_net_send_one_max(const struct onrp_net *n, const struct onrp_mac *mac, uint32_t dst,
			     uint16_t ep);

/* ---- Text (net_fmt.c) -------------------------------------------------------------- */

/* "from 0x… on endpoint 0x1c6e (application) #7, 5 octets, RSSI …: "hello""
 * — printable text quoted, else hex. */
int onrp_net_rx_format(const struct onrp_net_rx *rx, char *buf, size_t cap);
/* "DLC/CVG: in …, out …, segments …/…, unknown endpoint …, …" */
int onrp_net_stats_format(const struct onrp_net_stats *s, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_NET_H_ */
