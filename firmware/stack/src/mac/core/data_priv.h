// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core for data on the allocation (4.2f), shared
 * by their files. Not an API. Design: doc/stack/mac.md "Data on the
 * allocation", "T2 implementation", "Link HPC".
 *
 *   dpdu.c        data PDUs: build (header by link state, T2, keep-alive,
 *                 SDU, padding to the part, seal) and open (replay)
 *   data_api.c    onrp_mac_data_send(), the SDU queues, indications
 *   ft_resp.c     FT: the response sealed in advance, the HARQ responder
 *   ft_dl.c       FT: DL HARQ per child, DL occurrences
 *   ft_data.c     FT: occurrences (UL window), uplinks, forgetting
 *   ft_ra.c       FT: data off the allocation (4.7) — from the door,
 *                 its answer, DL to a child that listens
 *   pt_ra_data.c  PT: its uplink by random access (4.7)
 *   pt_lis.c      PT: always listening between its operations (4.7)
 *   pt_data.c     PT: its occurrences — UL, DL window, the timer
 *   pt_harq.c     PT: UL HARQ, keep-alive, loss; what the FT sent
 *   pt_t2.c       PT: the grid by T2 (anchor + drift), beacon fallback
 *   status_data.c status and text of the above
 */

#ifndef ONRP_MAC_DATA_PRIV_H_
#define ONRP_MAC_DATA_PRIV_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "assoc_priv.h"

enum mac_dl_state { MAC_DL_NONE = 0, MAC_DL_READY = 1, MAC_DL_SENT = 2 };

/* The HARQ process of each direction: one TB in flight per link
 * (impl.: one UL and one DL resource per occurrence). */
#define MAC_UL_PROCESS 0U
#define MAC_DL_PROCESS 0U
#define MAC_NO_IX      0xFFU

/* An operation that ran: ok, or a HARQ answer the radio sent as format 6
 * (its soft buffer ran out, 5.5.2). */
static inline bool mac_ran(uint8_t result)
{
	return result == ONRP_PHY_OK || result == ONRP_PHY_OK_HARQ_RESET;
}

/* TS 103 636-4 5.5.1: redundancy versions in the order 0, 2, 3, 1. */
uint8_t mac_rv(uint8_t transmission);

/* Shared with the HARQ responder (interrupt context): loads acquire,
 * stores release (GCC / Clang builtins; one core, aligned words). */
static inline uint32_t mac_ld(const uint32_t *p)
{
	return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}

static inline void mac_st(uint32_t *p, uint32_t v)
{
	__atomic_store_n(p, v, __ATOMIC_RELEASE);
}

/* ---- dpdu.c --------------------------------------------------------------------- */

/* Header of a data PDU (5.9.1.3, S1). */
enum mac_dhdr {
	MAC_DH_DATA,     /* DATA MAC PDU header, MAC security 01: the link HPC */
	MAC_DH_ONE_TIME, /* Unicast header, Security Info IE One time HPC */
	MAC_DH_RESYNC,   /* ... Resynchronizing HPC: sets up the link HPC */
	MAC_DH_HPC_REQ,  /* ... One time HPC with HPC request */
};

struct mac_dpdu_tx {
	uint8_t hdr;           /* enum mac_dhdr (security.mode 0: plain DATA header) */
	bool plain;            /* FT: to a pledge, no MAC security (4.3b) */
	uint32_t peer;         /* receiver's Long RD ID */
	bool t2;               /* the tagged time correction (FT) */
	uint16_t t2_sn;
	uint8_t t2_rv;
	int32_t t2_ticks;
	bool release;          /* Association Release (6.4.2.6), MAC_DH_ONE_TIME */
	uint8_t rel_cause;
	bool keepalive;        /* Keep alive IE (6.4.3.14) */
	uint8_t route;         /* OpenNR+ route IE (4.5, E1): 0 none, 1 route, 2 no longer */
	const struct onrp_mac_route_ie *route_ch; /* ... its channels to keep off */
	const uint8_t *sdu;    /* user plane flow 1 */
	uint16_t sdu_len;
	uint8_t subslots;      /* fill the part: TBS of this length at radio.mcs */
	uint8_t key_pref;      /* 1 + the Key Index to seal with if held; 0: the sealing pair */
};

/* Build and seal into buf with the next (SN, HPC) of tx; *sn / *hpc
 * return them. The length, or a negative errno (-EMSGSIZE: does not
 * fit the part). */
int mac_dpdu_build(const struct onrp_mac *mac, struct onrp_sec_tx_ctr *tx,
		   const struct mac_dpdu_tx *in, uint8_t *buf, size_t cap, uint16_t *sn,
		   uint32_t *hpc);
/* Octets left for an SDU in a PDU of that header, with / without T2. */
int mac_dpdu_room(const struct onrp_mac *mac, uint8_t hdr, bool t2, uint8_t subslots);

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
	bool has_route;        /* the OpenNR+ route IE (4.5) ... */
	bool route;            /* ... route (1) or no longer (0) */
	struct onrp_mac_route_ie route_ie;
	const uint8_t *sdu;    /* into buf */
	uint16_t sdu_len;
	uint8_t buf[ONRP_PHY_RX_MAX_LEN];
};

/* Open a PDU from `peer` against its counter rx (not updated: the
 * caller accepts). plain_ok: the link has no MAC security (security.mode
 * 0, or a join link, 4.3b). 0; -ENOMSG not a data PDU for us; -EACCES
 * plain on a secured link, sealed on a join link, or no keys; -ENOENT no
 * HPC known for a DATA header; -EALREADY replay; -EBADMSG MIC wrong
 * (5.9.1.2). */
int mac_dpdu_open(const struct onrp_mac *mac, const struct onrp_sec_rx_ctr *rx, uint32_t peer,
		  bool plain_ok, const uint8_t *pdu, size_t len, struct mac_dpdu_rx *d);

/* A HARQ duplicate of the TB accepted last on its process (5.5.2: our
 * ACK got lost): the same NDI and the same MAC SN — the 1-bit NDI alone
 * aliases after two lost TBs. err: what mac_dpdu_open() returned (mode 1:
 * the replay window refused the SN). And: a TB was accepted. */
bool mac_harq_dup(const struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, int err,
		  const struct mac_dpdu_rx *d);
void mac_harq_took(struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, uint16_t sn);

/* ---- data_api.c ---------------------------------------------------------------- */

uint64_t mac_ul_period_ticks(const struct onrp_mac *mac);
/* The guard of the windows on the allocation (t2.guard_us), and the part
 * of it that fits in front of a window opened `room` ticks after the
 * end of the radio's previous operation (its gap). */
uint32_t mac_t2_guard(const struct onrp_mac *mac);
uint32_t mac_t2_early(const struct onrp_mac *mac, uint32_t room);
void mac_data_ind_rx(const struct onrp_mac *mac, uint32_t peer, uint16_t peer_short,
		     bool pledge, const struct onrp_phy_rx_info *rx, const struct mac_dpdu_rx *d);
/* What became of a queued SDU (ONRP_MAC_IND_DATA_TX). */
enum mac_data_end {
	MAC_DATA_DELIVERED, /* HARQ ACK */
	MAC_DATA_GIVEN_UP,  /* harq.max_retx without one */
	MAC_DATA_FLUSHED,   /* the association ended with it in the queue (5.8.6) */
};
void mac_data_ind_tx(const struct onrp_mac *mac, uint32_t peer, uint32_t handle,
		     enum mac_data_end end, uint8_t transmissions);

/* ---- ft_resp.c, ft_dl.c, ft_data.c ------------------------------------------------- */

bool mac_ft_harq_responder(struct onrp_phy *phy, const struct onrp_phy_harq_req *req,
			   struct onrp_phy_tx *resp, void *user);
/* Seal the child's next response (T2, DL TB if ready) and publish it. */
void mac_ft_resp_prepare(struct onrp_mac *mac, struct onrp_mac_child *c);
/* Withdraw it from the responder (before the child is freed). */
void mac_ft_resp_withdraw(struct onrp_mac_child *c);
/* The responder handed out a response since `seen`: account for it. */
void mac_ft_resp_taken(struct onrp_mac *mac, struct onrp_mac_child *c);
void mac_ft_resp_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
int mac_ft_child_ix(const struct onrp_mac *mac, const struct onrp_mac_child *c);

/* DL: the head of the child's queue becomes its TB (READY). */
void mac_ft_dl_next(struct onrp_mac *mac, struct onrp_mac_child *c);
/* The TB of entry e, sealed in the child's current link state. */
int mac_ft_dl_build(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_sdu_q *e);
/* A transmission of the DL TB went out (or did not: undo). */
void mac_ft_dl_sent(struct onrp_mac *mac, struct onrp_mac_child *c);
void mac_ft_dl_unsent(struct onrp_mac *mac, struct onrp_mac_child *c);
/* The child's uplink carried feedback for our process (or none). */
void mac_ft_dl_feedback(struct onrp_mac *mac, struct onrp_mac_child *c, bool has, bool ack);
/* A listen occurrence with a DL TB ready: send it in the DL part. */
bool mac_ft_dl_occasion(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f);
void mac_ft_dl_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* Drop the child's DL SDUs (given up: link gone). */
void mac_ft_dl_flush(struct onrp_mac *mac, struct onrp_mac_child *c);
uint8_t mac_ft_dl_queued(const struct onrp_mac *mac, uint32_t peer);

/* A child (re)joined: fresh data state, first response prepared. */
void mac_ft_data_begin(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t frame);
/* Earliest occurrence frame still to handle (UINT32_MAX: none). */
uint32_t mac_ft_data_next(const struct onrp_mac *mac);
/* Occurrences of frame f: UL windows, DL occurrences. */
void mac_ft_data_due(struct onrp_mac *mac, uint64_t now, uint32_t f);
void mac_ft_data_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* A Resynchronizing HPC from the child: the link HPC for both directions;
 * its Association Release (5.8.6). */
void mac_ft_link_setup(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t hpc, uint16_t sn);
void mac_ft_released(struct onrp_mac *mac, struct onrp_mac_child *c, uint8_t cause);
/* The header the child's next PDU gets (S1). */
uint8_t mac_ft_hdr_kind(const struct onrp_mac *mac, const struct onrp_mac_child *c);

/* ft_ra.c (4.7): what the door received (data from a child, else
 * association signalling); a DL TB to a child that listens, now; the
 * feedback deadlines of those; a unicast TX of ours went out. */
void mac_ft_door_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx);
void mac_ft_ra_dl(struct onrp_mac *mac, struct onrp_mac_child *c);
void mac_ft_ra_tick(struct onrp_mac *mac, uint64_t now);
/* When the FT's timer must run for those (0: nothing). */
uint64_t mac_ft_ra_wake(const struct onrp_mac *mac);
void mac_ft_ra_utx_done(struct onrp_mac *mac, uint32_t peer, uint32_t seq, uint8_t result);

/* ft_child.c: children silent for keepalive.forget_after UL periods are
 * lost (5.8.7). */
void mac_ft_child_forget(struct onrp_mac *mac, uint64_t now);
/* A child occurrence (or a block-0 one in the next frame) in frame f. */
bool mac_ft_data_in(const struct onrp_mac *mac, uint32_t f);

/* ---- pt_data.c, pt_harq.c, pt_t2.c ------------------------------------------------- */

/* Associated: data state from the response's (HPC, SN) on; UL_PERIOD
 * from its Association Control IE (0: ours). */
/* A new slot for the association (4.5, a mode change), next occurrence on. */
void mac_pt_data_realloc(struct onrp_mac *mac, uint64_t now);
void mac_pt_data_begin(struct onrp_mac *mac, uint64_t now, uint32_t ft_hpc, uint16_t ft_sn,
		       uint16_t ul_period_s);
/* The association ended: operations cancelled, queue given up. */
void mac_pt_data_end(struct onrp_mac *mac);
void mac_pt_data_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_data_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* Deadlines for the timer: the next occurrence, the T2 fallback. */
uint64_t mac_pt_data_wake(const struct onrp_mac *mac);

/* Something to send in the occurrence of frame f (5.4.3): an SDU, a
 * retransmission, feedback, the Resynchronizing HPC, a release, the
 * keep-alive. */
bool mac_pt_ul_wanted(const struct onrp_mac *mac, uint32_t f);
/* The TB for the occurrence of frame f (new or a retransmission) and its
 * HARQ fields; < 0 if none could be built. */
int mac_pt_ul_tb(struct onrp_mac *mac, uint32_t f, struct onrp_phy_harq *h);
/* The same for random access (4.7): a TB of n subslots; its length. */
int mac_pt_ul_tb_ra(struct onrp_mac *mac, uint32_t f, uint8_t n);
/* The TB was answered (ACK; in frame f) / NACKed or not answered. */
void mac_pt_ul_acked(struct onrp_mac *mac, uint32_t f);
void mac_pt_ul_nacked(struct onrp_mac *mac, bool rv0);
/* Open a PDU from the FT (T2, SDU up, release, HPC request): MAC_DL_*
 * or 0; *sdu: it carried one. */
enum { MAC_DL_OPENED = 1, MAC_DL_DUP = 2 };
int mac_pt_dl_open(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now,
		   bool *sdu);
/* pt_ra_data.c, pt_lis.c (4.7): the link has no allocation (associated)
 * / always listens; the uplink by random access when there is something;
 * the RA job's answer / its window ended without one; the listening RX
 * (tick, stop before another operation, its events, its deadline). */
bool mac_pt_ra_ul(const struct onrp_mac *mac);
uint8_t mac_pt_ra_len(const struct onrp_mac *mac);
void mac_pt_ra_data_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_ra_data_rx(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx);
void mac_pt_ra_data_noresp(struct onrp_mac *mac, uint64_t now);
bool mac_pt_lis_wanted(const struct onrp_mac *mac);
void mac_pt_lis_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_lis_stop(struct onrp_mac *mac);
void mac_pt_lis_before(struct onrp_mac *mac, uint64_t t);
/* PT: when its timer must run for the uplink by random access (0: no). */
uint64_t mac_pt_ra_data_wake(const struct onrp_mac *mac);
void mac_pt_lis_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
uint64_t mac_pt_lis_wake(struct onrp_mac *mac);

/* KeepAlivePeriod (UL_PERIOD) in frames. */
uint32_t mac_ul_period_frames(const struct onrp_mac *mac);
/* The end of an occurrence in which our UL went out. */
void mac_pt_ul_done(struct onrp_mac *mac, uint64_t now);
/* What the FT sent in a DL window (RX or RX_ERR). */
void mac_pt_dl_rx(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* Release in the next occurrence (5.8.6: "on a RACH or scheduled
 * resource"); false if that cannot be (no allocation). */
bool mac_pt_data_release(struct onrp_mac *mac, uint8_t cause);

void mac_pt_t2_record(struct onrp_mac *mac, uint16_t sn, uint8_t rv, uint32_t frame, uint64_t t);
void mac_pt_t2_apply(struct onrp_mac *mac, const struct onrp_mac_time_corr *tc, uint64_t now);
/* The PT follows T2 only (associated, a fresh correction): no beacons. */
bool mac_pt_t2_follows(const struct onrp_mac *mac);
/* T2 went stale: follow the Cluster Beacons again. */
void mac_pt_t2_tick(struct onrp_mac *mac, uint64_t now);
uint64_t mac_pt_t2_deadline(const struct onrp_mac *mac);

/* pt.c: plan the next Cluster Beacon window again (T2 fallback); the
 * FT is gone (loss.max_missed responses or beacons missed). */
void mac_pt_cb_resume(struct onrp_mac *mac, uint64_t now);
void mac_pt_sync_lost(struct onrp_mac *mac, uint8_t missed, uint64_t now);
/* pt_resp.c: the FT released us (5.8.6). */
void mac_pt_assoc_released(struct onrp_mac *mac, uint8_t cause, uint64_t now);

/* ---- status_data.c ------------------------------------------------------------------ */

void mac_status_data(const struct onrp_mac *mac, struct onrp_mac_status *st);
int mac_status_data_format(const struct onrp_mac_status *st, char *buf, size_t cap);
/* ONRP_MAC_IND_DATA / _DATA_TX as one line. */
int mac_data_ind_format(const struct onrp_mac_ind *ind, char *buf, size_t cap);

#endif /* ONRP_MAC_DATA_PRIV_H_ */
