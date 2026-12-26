// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — association (TS 103 636-4 5.8), random access
 * (5.3) and the allocation per link (R1): states, the allocation as both
 * sides see it, the FT's children, the frame map. Part of
 * <onrp/mac/core.h>; include that. Design: doc/stack/mac.org.
 */

#ifndef ONRP_MAC_ASSOC_H_
#define ONRP_MAC_ASSOC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/airtime.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The most children a cell may keep: assoc.max_children's range. */
#define ONRP_MAC_CHILD_LIMIT 32U

/* Children an FT keeps, its table (CONFIG_ONRP_MAC_CHILD_MAX, at most
 * ONRP_MAC_CHILD_LIMIT). assoc.max_children limits it at runtime: a cell
 * takes the lower of the two. */
#ifndef ONRP_MAC_CHILD_MAX
#if defined(CONFIG_ONRP_MAC_CHILD_MAX)
#define ONRP_MAC_CHILD_MAX ((unsigned int)CONFIG_ONRP_MAC_CHILD_MAX)
#else
#define ONRP_MAC_CHILD_MAX ONRP_MAC_CHILD_LIMIT
#endif
#endif

/* PT: where its association stands. */
enum onrp_mac_assoc_state {
	ONRP_MAC_ASSOC_NONE,      /* not associated, not trying (off, no keys, no RACH yet) */
	ONRP_MAC_ASSOC_RA,        /* Association Request waiting for its start position (5.3.3) */
	ONRP_MAC_ASSOC_WAIT,      /* sent, response window open (5.3.4) */
	ONRP_MAC_ASSOC_DONE,      /* associated (5.8.5), allocation known */
	ONRP_MAC_ASSOC_HOLD,      /* rejected or released by the FT: waiting rejectTime */
	ONRP_MAC_ASSOC_RELEASING, /* Association Release waiting for its start position (5.8.6) */
};

const char *onrp_mac_assoc_state_str(uint8_t state);

/* One allocation (Resource Allocation IE, cl. 6.4.3.3; R1): one block
 * of the frame map every `repeat` frames, UL then DL. */
struct onrp_mac_alloc_info {
	bool valid;
	uint8_t block;         /* FT: block of the frame map; PT: ul_start / pitch if known */
	uint8_t ul_start;      /* first subslot of the UL part (PT transmits) */
	uint8_t dl_start;      /* first subslot of the DL part (PT receives) */
	uint8_t len;           /* subslots of each part */
	uint8_t repeat;        /* frames between occurrences (1..255) */
	uint8_t listen_every;  /* the PT listens in every n-th occurrence (impl.) */
	uint32_t first_frame;  /* FT: frame number of the first occurrence; PT: its frame count */
	uint8_t first_sfn;     /* SFN value of the IE: the first occurrence */
	/* Status only: the next occurrence from now. */
	uint8_t next_sfn;
	uint64_t next_time;    /* our time of its UL start; 0 = unknown */
};

/* Association events (ONRP_MAC_IND_ASSOC). */
enum onrp_mac_assoc_event {
	ONRP_MAC_ASSOC_ACCEPTED, /* PT: associated; FT: a child joined (or re-associated) */
	ONRP_MAC_ASSOC_REJECTED, /* PT: the FT rejected us; FT: we rejected a request */
	ONRP_MAC_ASSOC_RELEASED, /* Association Release sent or received (5.8.6) */
	ONRP_MAC_ASSOC_LOST,     /* PT: association dropped locally (sync lost, bad nonce) */
	/* PT: the FT answered none of its Association Requests (16 in a row,
	 * pt_noresp.c): it selects an FT again. Secured where the FT drops
	 * them, a node that missed a key change sees this (K2). */
	ONRP_MAC_ASSOC_UNANSWERED,
};

struct onrp_mac_assoc_ind {
	uint8_t event;          /* enum onrp_mac_assoc_event */
	uint8_t role;           /* enum onrp_mac_role of the reporting side */
	uint32_t peer_long_id;  /* PT: the FT; FT: the child */
	uint16_t peer_short_id;
	uint8_t cause;          /* REJECTED: reject cause; RELEASED: release cause */
	uint16_t reject_time_s; /* REJECTED */
	bool by_peer;           /* RELEASED: the peer sent it */
	bool power_const;       /* FT: the child's Power Const (6.4.2.4); PT: ours */
	bool ft_mode;           /* FT: the child's FT Mode */
	/* FT, ACCEPTED: the child's Setup Cause (-4 6.4.2.4, enum
	 * onrp_mac_setup_cause) — initial or new flows: it starts its flows
	 * anew; else it kept them across the association. */
	uint8_t setup_cause;
	/* ACCEPTED: the link — FT: its profile's name and what it
	 * gave; PT: what the FT sent (profile NULL). */
	const char *profile;
	struct onrp_airtime_link link;
	bool pledge;            /* a join link without MAC security: its Long RD ID is
				 * a claim only; also when it ends (FT) */
	int16_t rssi_2;         /* of the PDU that caused it, 0.5 dBm */
	struct onrp_mac_alloc_info alloc; /* ACCEPTED */
};

/* Security state of a link (S1). */
enum onrp_mac_link_sec {
	ONRP_MAC_LINK_PLAIN,     /* security.mode 0, or a pledge's join link */
	ONRP_MAC_LINK_MODE1,     /* association sealed, link HPC not set up yet */
	ONRP_MAC_LINK_HPC,       /* link HPC set up by the child's Resynchronizing HPC */
};

/* An FT's child (onrp_mac_child_get()). */
struct onrp_mac_child_info {
	uint32_t long_id;
	uint16_t short_id;
	bool power_const;       /* its Association Request: Power Const (6.4.2.4) */
	bool ft_mode;           /* ... and FT Mode */
	const char *profile;     /* its airtime profile and the link it gave */
	struct onrp_airtime_link link;
	uint8_t sec;            /* enum onrp_mac_link_sec */
	bool pledge;            /* a join link: plain in a secured network */
	bool release_pending;   /* an Association Release waits for its DL occurrence */
	struct onrp_mac_alloc_info alloc;
	uint32_t last_seen_ms;  /* since its last PDU */
	int16_t rssi_2;         /* 0.5 dBm */
	int16_t snr;            /* 0.25 dB */
	uint8_t mcs;            /* the downlink's MCS to it now (link adaptation) */
	bool t2_valid;          /* a correction measured on its uplink */
	int32_t t2_corr;        /* the last one, ticks (> 0: the child was late) */
	uint8_t queued;         /* DL SDUs waiting for it */
};

/* The frame map as built (doc/stack/mac.org), in subslots of a frame. */
struct onrp_mac_fmap_info {
	uint8_t beacon_len;     /* beacon area from subslot 0, only in frames with a beacon */
	uint8_t pitch;          /* block to block */
	uint8_t blocks;         /* blocks per frame */
	uint8_t ul_len, gap, dl_len; /* inside a block: UL, gap D, DL (then the guard) */
	uint8_t guard;          /* G: the radio's gap after a block (any part length) */
	uint8_t door_start;     /* door (RACH) area, every rach.every_frames frames */
	uint8_t door_len;
	uint8_t door_ann_start; /* what the last Cluster Beacon announced (busy subslots out) */
	uint8_t door_ann_len;
	uint8_t resp_block;     /* kept free in door frames for the RA responses */
	uint64_t busy;          /* bit s: subslot s measured busy (last-minute scan, 5.1.3) */
	bool busy_valid;        /* a measurement exists */
};

/* One line for a child (no newline); returns what snprintf would write. */
int onrp_mac_child_format(const struct onrp_mac_child_info *c, char *buf, size_t cap);
struct onrp_mac;

/* An FT's data to the child long_id: its DL TB, what is queued, how it
 * listens, its transfer slot (status_dl.c); -ENOENT no such child. */
int onrp_mac_child_dl_format(const struct onrp_mac *mac, uint32_t long_id, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_ASSOC_H_ */
