// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ data service — the instance's state, so a caller can allocate
 * it: counters, CVG flows, the SDUs on their way out, forwarded and
 * coming in. Part of <onrp/net.h>, included there after the constants
 * and the configuration; include that.
 */

#ifndef ONRP_NET_STATE_H_
#define ONRP_NET_STATE_H_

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
	uint32_t share_full; /* refused: that far end holds half the send buffers */
	/* A router */
	uint32_t fwd_in;     /* children's uplinks taken to forward */
	uint32_t fwd_out;    /* ... delivered to the parent (HARQ) */
	uint32_t fwd_lost;   /* ... given up: no buffer, too long, expired, link gone */
	uint32_t fwd_retx;   /* forwarded DLC PDUs sent again (5.2.6) */
	uint32_t hop_limit;  /* uplinks dropped at the hop limit (L1) */
	uint32_t loop;       /* our own uplinks come back (L1): should stay 0 */
	/* Downlink over routers (rule D1) */
	uint32_t reg_out;    /* Route Registers sent */
	uint32_t reg_in;     /* sink: Route Registers taken */
	uint32_t dl_routed;  /* sink: downlinks with a source route */
	uint32_t dl_flooded; /* sink / router: downlinks flooded */
	uint32_t dl_fwd;     /* router: downlinks passed on */
	uint32_t route_err;  /* router: Route Errors sent; sink: received */
	/* Joining through routers (J1, J2) */
	uint32_t relay_up;   /* router: pledges' join messages passed up */
	uint32_t relay_down; /* router: answers passed to its pledges */
	uint32_t relay_drop; /* router: relay messages dropped (not its pledge, bad) */
	/* QoS 1 (rule Q1) */
	uint32_t arq_ok;     /* SDUs the far end confirmed */
	uint32_t arq_retx;   /* ... sent again, whole */
	uint32_t arq_polls;  /* ... asked about instead (a long one, ARQ Poll IE) */
	uint32_t arq_lost;   /* ... given up: cvg.arq_life_ms over */
	uint32_t fb_out;     /* ARQ Feedback sent */
	uint32_t fb_in;      /* ARQ Feedback taken */
	uint32_t fb_drop;    /* ... owed but dropped: the table full */
	/* To all, the broadcast window (rule M1) */
	uint32_t all_out;    /* sink: SDUs into its window */
	uint32_t all_in;     /* SDUs to all taken (duplicates not) */
	uint32_t all_fwd;    /* router: ... passed on into its own window */
	uint32_t all_drop;   /* router: ... not passed on (its window full, too short) */
};

/* A CVG flow: the far end (the backend at a PT, a child at the sink), an
 * endpoint, its sequence numbers. */
struct onrp_net_flow {
	uint32_t peer;
	uint32_t rx_seen; /* bit i: rx_top - i received */
	uint32_t used_at; /* for the eviction */
	uint16_t ep;
	uint16_t tx_sn;   /* the next one we send */
	uint16_t rx_top;  /* the highest one received */
	uint16_t rx_s;    /* when the last one came, s (16 bits of it) */
	bool used;
	bool join;        /* over a join link: apart from the member's of that ID */
	bool rx_valid;
};

/* A CVG SDU on its way out, DLC PDU by DLC PDU. */
struct onrp_net_txq {
	bool used;
	bool pdu_live;       /* a DLC SDU is formed: dlc_sn, pdu_since_us hold */
	const void *mac;     /* the MAC instance it goes through (a router has two) */
	uint32_t peer;       /* the link: the MAC peer (next hop; 0 a PT's parent) */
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
	uint8_t arq_segs;    /* ... of them for this pass of a QoS 1 SDU (net_arq.c) */
	bool arq_long;       /* it went out in several: asked about before sent again */
	bool arq_nack;       /* the far end has not got it: again, whole */
	uint8_t retx;        /* PDUs sent again */
	bool ctl;            /* sdu is a CVG PDU of ARQ signalling, no payload */
	bool join;           /* over a join link, a CoJP message; else never over one */
	uint8_t arq;         /* QoS 1: enum net_arq (net_priv.h), 0 none */
	uint8_t arq_tries;   /* ... times the whole SDU went out */
	uint64_t arq_due_us; /* ... waiting for the feedback: again then */
	uint64_t arq_end_us; /* ... CVG_TX_discard_timer over (6.2.11) */
	uint64_t in_us;      /* when the SDU came (the Delay field) */
	uint64_t pdu_since_us; /* when the DLC SDU was formed (5.2.7.2) */
	uint8_t *sdu;        /* its buffer, short or long (onrp_net_init()) */
	uint16_t cap;        /* ... and how much that holds */
};

/* A DLC SDU (routing header + CVG PDU, or a DLC Extension header chain,
 * ext) on its way on over a link: a router's forwarded ones, a node's
 * Route Register. */
struct onrp_net_fwd {
	bool used;
	bool ext;            /* sdu is the chain of IE Type 0110 (dlc_ext.c) */
	struct onrp_mac *mac; /* the link: its MAC, and on it */
	uint32_t peer;       /* ... the child (FT), 0 the parent (PT) */
	bool pdu_live;       /* sent once: dlc_sn and since_us hold */
	uint8_t retx;
	uint16_t dlc_sn;
	uint16_t len;
	uint32_t mac_handle; /* the PDU in the MAC, 0 none */
	uint64_t in_us;      /* when it came (the Delay field) */
	uint64_t since_us;   /* first sent (dlc.tx_discard_ms) */
	uint8_t sdu[ONRP_NET_FWD_LEN];
};

/* A Route Register the sink took: node, the Source Routing ID it gave
 * (its parent, or the source routing RD above it), when (s). */
struct onrp_net_reg {
	uint32_t node;
	uint32_t via;
	uint32_t at_s;
};

/* ARQ Feedback owed (QoS 1): for the SDU sn of dst's flow on ep, back
 * over the MAC it came through. */
struct onrp_net_fb {
	bool used;
	bool nack;
	struct onrp_mac *mac;
	uint32_t dst;
	uint16_t ep;
	uint16_t sn;
};

/* A CVG SDU coming in, segment by segment. */
struct onrp_net_rxq {
	bool used;
	bool join;         /* over a join link (net_seg.c) */
	uint32_t src;      /* the flow: routing source, endpoint */
	uint16_t ep;
	uint16_t sn;       /* CVG sequence number */
	uint16_t total;    /* known once the last segment came; 0 before */
	uint16_t got;      /* octets received */
	uint8_t segs;      /* segments taken */
	uint32_t last_ms;  /* its last new segment (cvg.rx_discard_ms from then) */
	uint8_t *seen;     /* bit per octet received */
	uint8_t *sdu;      /* its buffer, short or long (onrp_net_init()) */
	uint16_t cap;      /* ... and how much that holds */
};

struct onrp_net {
	uint32_t long_id; /* own Long RD ID */
	bool sink;        /* the FT with the backend connection (5.2.8.2) */
	struct onrp_net_cfg cfg;
	struct onrp_net_ep ep[ONRP_NET_EP_MAX]; /* the endpoints served */
	uint8_t n_ep;
	uint16_t sn_next; /* the first CVG sequence number of the next new flow:
			   * from a random one on, past every one sent */
	uint16_t dlc_sn;  /* the next DLC sequence number (all links, impl.) */
	uint32_t clock;
	uint32_t tx_seq;
	struct onrp_net_flow flow[ONRP_NET_FLOW_MAX];
	/* The short ones first, then the long ones. */
	struct onrp_net_txq tx[ONRP_NET_TX_BUFS];
	struct onrp_net_rxq rx[ONRP_NET_RX_BUFS];
	uint8_t tx_short[ONRP_NET_TX_SHORT][ONRP_NET_SDU_SHORT];
	uint8_t rx_short[ONRP_NET_RX_SHORT][ONRP_NET_SDU_SHORT];
	uint8_t rx_short_seen[ONRP_NET_RX_SHORT][(ONRP_NET_SDU_SHORT + 7U) / 8U];
#if CONFIG_ONRP_NET_TX_LONG_BUFS > 0
	uint8_t tx_long[ONRP_NET_TX_LONG][ONRP_NET_SDU_MAX];
#endif
#if CONFIG_ONRP_NET_RX_LONG_BUFS > 0
	uint8_t rx_long[ONRP_NET_RX_LONG][ONRP_NET_SDU_MAX];
	uint8_t rx_long_seen[ONRP_NET_RX_LONG][(ONRP_NET_SDU_MAX + 7U) / 8U];
#endif
	struct onrp_net_fb fb[ONRP_NET_FB_MAX];
	/* The sink's SDUs to all in its window: the MAC's handle, ours — a
	 * ring as long as the MAC's queue: the oldest is done when it is
	 * reused (a stop forgets the MAC's queue without a word). */
	struct {
		uint32_t mac_handle;
		uint32_t handle;
	} all[ONRP_NET_ALL_Q];
	uint8_t all_ix;
	/* A router (onrp_net_router_set()): its PT towards the sink, its FT
	 * for its children, what it forwards. */
	struct onrp_mac *up;
	struct onrp_mac *down;
	struct onrp_net_fwd fwd[ONRP_NET_FWD_BUFS];
	/* The sink: who registered which parent (-5 5.2.9.2, D1). */
	struct onrp_net_reg reg[ONRP_NET_REG_MAX];
	struct onrp_net_stats stats;
};

#endif /* ONRP_NET_STATE_H_ */
