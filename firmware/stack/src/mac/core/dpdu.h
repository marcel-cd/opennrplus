// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's data PDUs (dpdu.c; doc/stack/mac.org "Data on the
 * allocation", "Link HPC"): what goes into one, what came out of one,
 * and the HARQ duplicate check. Part of data_priv.h; not an API.
 */

#ifndef ONRP_MAC_DPDU_H_
#define ONRP_MAC_DPDU_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/sec.h>
#include <onrp/phy.h>

/* The "route for me" IE in a data PDU: mux header (MAC_Ext 01, length)
 * + 7 (<onrp/mac/ie.h>). */
#define MAC_ASK_IE_LEN 9U

/* Header of a data PDU (5.9.1.3, S1). */
enum mac_dhdr {
	MAC_DH_DATA,     /* DATA MAC PDU header, MAC security 01: the link HPC */
	MAC_DH_ONE_TIME, /* Unicast header, Security Info IE One time HPC */
	MAC_DH_RESYNC,   /* ... Resynchronizing HPC: sets up the link HPC */
	MAC_DH_HPC_REQ,  /* ... One time HPC with HPC request */
};

struct mac_dpdu_tx {
	uint8_t hdr;           /* enum mac_dhdr (security.mode 0: plain DATA header) */
	bool plain;            /* FT: to a pledge, no MAC security */
	uint32_t peer;         /* receiver's Long RD ID */
	bool t2;               /* the tagged time correction (FT) */
	uint16_t t2_sn;
	uint8_t t2_rv;
	int32_t t2_ticks;
	uint8_t joining;       /* ... with it: enum onrp_mac_joining (J2) */
	bool release;          /* Association Release (6.4.2.6), MAC_DH_ONE_TIME */
	uint8_t rel_cause;
	bool keepalive;        /* Keep alive IE (6.4.3.14) */
	uint8_t route;         /* OpenNR+ route IE (E1): 0 none, 1 route, 2 no longer */
	const struct onrp_mac_route_ie *route_ch; /* ... its channels to keep off */
	const struct onrp_mac_ask_ie *ask; /* PT: "route for me" it heard, or NULL */
	bool mem_full;         /* FT: RD Status IE "memory full" (H1) */
	/* FT: its Route Info IE (-4 6.4.3.2), sealed — a child takes the
	 * route from here (S1) — with the CDC's number (-5 C.2.1.1). */
	const struct onrp_mac_route_info *route_info;
	const struct onrp_mac_ie_val *alloc; /* FT: a Resource Allocation IE, a move */
	/* FT: its cell's next channel (F1) or beacon period (S1) — a Cluster
	 * Beacon IE and the Random Access Resource IE after it (6.4.2.3). */
	const struct onrp_mac_ie_val *cb;
	const struct onrp_mac_ie_val *cb_rach;
	const uint8_t *sdu;    /* user plane flow 1 */
	uint16_t sdu_len;
	uint8_t subslots;      /* fill the part: TBS of this length at mcs */
	uint8_t mcs;           /* the block's MCS (the link's, la.c) */
	uint8_t key_pref;      /* 1 + the Key Index to seal with if held; 0: the sealing pair */
	/* FT, the update's TBs (ft_xtx.c): the SDU written in place by
	 * fill (its length, 0 none: -ENODATA), at most fill_max octets, with
	 * a 16-bit length. */
	int (*fill)(void *ctx, uint8_t *dst, size_t cap);
	void *fill_ctx;
	size_t fill_max;
};

/* Build and seal into buf with the next (SN, HPC) of tx; *sn / *hpc
 * return them. The length, or a negative errno (-EMSGSIZE: does not
 * fit the part; -EOVERFLOW: tx is at its end, onrp/mac/sec.h). */
int mac_dpdu_build(const struct onrp_mac *mac, struct onrp_sec_tx_ctr *tx,
		   const struct mac_dpdu_tx *in, uint8_t *buf, size_t cap, uint16_t *sn,
		   uint32_t *hpc);
/* Octets left for an SDU in a PDU of that header at that MCS, with /
 * without T2. */
int mac_dpdu_room(const struct onrp_mac *mac, uint8_t mcs, uint8_t hdr, bool t2,
		  uint8_t subslots);
/* ... for one SDU with a 16-bit length, not capped at ONRP_MAC_SDU_MAX
 * (the update's TBs). */
int mac_dpdu_room_long(const struct onrp_mac *mac, uint8_t mcs, uint8_t hdr, bool t2,
		       uint8_t subslots);

/* A received data PDU, opened. */
struct mac_dpdu_rx {
	struct onrp_mac_hdr hdr;
	bool secured;          /* MIC verified */
	bool has_iv;           /* a Security Info IE with HPC */
	uint8_t iv_type;       /* enum onrp_mac_iv_type */
	uint32_t hpc;          /* the HPC it was opened with */
	uint8_t key_index;     /* the Key Index it was opened with (K2) */
	bool has_t2;
	struct onrp_mac_time_corr t2;
	bool keepalive;
	bool has_rel;
	uint8_t rel_cause;
	bool has_route;        /* the OpenNR+ route IE (E1) ... */
	bool route;            /* ... route (1) or no longer (0) */
	struct onrp_mac_route_ie route_ie;
	bool mem_full;         /* PT: its FT says "memory full" (RD Status IE) */
	bool has_alloc;        /* PT: a new slot from its FT (Resource Allocation IE) */
	struct onrp_mac_res_alloc alloc;
	bool has_win;          /* PT: its FT's broadcast window (Add 1, DL) */
	struct onrp_mac_res_alloc win;
	bool has_xfer;         /* PT: its transfer slot (Add 1, DL + UL) */
	struct onrp_mac_res_alloc xfer;
	bool has_cb;           /* PT: its FT's Cluster Beacon IE by unicast (F1, S1) */
	bool has_route_info;   /* PT: its FT's Route Info IE by unicast: route, CDC's number */
	struct onrp_mac_route_info route_info;
	struct onrp_mac_cluster_beacon cb;
	bool has_ask;          /* FT: a member passes on "route for me" */
	struct onrp_mac_ask_ie ask;
	const uint8_t *sdu;    /* into buf */
	uint16_t sdu_len;
	uint8_t buf[ONRP_PHY_RX_MAX_LEN];
};

/* Open a PDU from `peer` against its counter rx (not updated: the
 * caller accepts) and, for one that brings its own HPC, ours to it (tx) —
 * also its RD Broadcast (6.3.3.4), the broadcast window's: tx NULL. plain_ok: the link has no MAC security (security.mode
 * 0, or a join link). 0; -ENOMSG not a data PDU for us; -EACCES
 * plain on a secured link, sealed on a join link, or no keys; -ENOENT no
 * HPC known for a DATA header, or its own is not this link's (S1); -EALREADY replay; -EBADMSG MIC wrong
 * (5.9.1.2). */
int mac_dpdu_open(const struct onrp_mac *mac, const struct onrp_sec_rx_ctr *rx,
		  const struct onrp_sec_tx_ctr *tx, uint32_t peer, bool plain_ok,
		  const uint8_t *pdu, size_t len, struct mac_dpdu_rx *d);

/* A HARQ duplicate of the TB accepted last on its process (5.5.2: our
 * ACK got lost): the same NDI and the same MAC SN — the 1-bit NDI alone
 * aliases after two lost TBs. err: what mac_dpdu_open() returned (mode 1:
 * the replay window refused the SN). And: a TB was accepted. */
bool mac_harq_dup(const struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, int err,
		  const struct mac_dpdu_rx *d);
void mac_harq_took(struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, uint16_t sn);

#endif /* ONRP_MAC_DPDU_H_ */
