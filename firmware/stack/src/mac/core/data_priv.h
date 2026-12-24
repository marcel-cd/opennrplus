// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core for data on the allocation, shared
 * by their files. Not an API. Design: doc/stack/mac.org "Data on the
 * allocation", "T2 implementation", "Link HPC".
 *
 *   dpdu.c        data PDUs: build (header by link state, T2, keep-alive,
 *                 SDU, padding to the part, seal) and open (replay);
 *                 dpdu.h
 *   data_api.c    onrp_mac_data_send(), the SDU queues, indications
 *   data_wait.c   the time an SDU spends in the MAC (the Delay field)
 *   ft_resp.c     FT: the response sealed in advance, the HARQ responder
 *   ft_dl.c       FT: DL HARQ per child, DL occurrences
 *   ft_data.c     FT: occurrences (UL window), uplinks, forgetting
 *   ft_ra.c       FT: data off the allocation — from the door,
 *                 its answer, DL to a child that listens
 *   pt_ra_data.c  PT: its uplink by random access
 *   pt_lis.c      PT: always listening between its operations
 *   pt_data.c     PT: its occurrences — UL, DL window, the timer
 *   pt_harq.c     PT: UL HARQ, keep-alive, loss; what the FT sent
 *   pt_t2.c       PT: the grid by T2 (anchor + drift), beacon fallback
 *   status_data.c status and text of the above
 * The broadcast window: win_priv.h. What a parent says of its cell in
 * these answers, and what its child believes: word_priv.h.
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
/* la.c: link adaptation. A new link at `mcs`; a packet of the
 * peer heard with that SNR (0.25 dB); the CQI to report for it (Table
 * 6.2.2-3, 0: none); the peer's CQI; one of our blocks is done, at its
 * first transmission or not; the MCS of the next new block within
 * [floor, ceil]; the lowest MCS from `mcs` up whose block of `subslots`
 * carries an SDU of len octets (else mcs). */
uint8_t mac_ft_link_mcs(const struct onrp_mac *mac, const struct onrp_mac_child *c);
uint8_t mac_pt_link_mcs(const struct onrp_mac *mac);
void mac_la_reset(struct onrp_mac_la *la, uint8_t mcs);
void mac_la_heard(struct onrp_mac_la *la, int16_t snr_q2);
uint8_t mac_la_cqi(const struct onrp_mac_la *la);
void mac_la_fb(struct onrp_mac_la *la, uint8_t cqi);
void mac_la_result(struct onrp_mac_la *la, bool first_try);
uint8_t mac_la_pick(struct onrp_mac_la *la, uint8_t floor, uint8_t ceil);
/* ... the same without taking the step (the room promised upward); the
 * floor of a link whose blocks are `subslots` long. */
uint8_t mac_la_peek(const struct onrp_mac_la *la, uint8_t floor, uint8_t ceil);
uint8_t mac_la_floor(const struct onrp_mac *mac, bool t2, uint8_t subslots, uint8_t ceil);
uint8_t mac_la_fit(const struct onrp_mac *mac, uint8_t mcs, uint8_t hdr, bool t2, uint8_t subslots,
		   size_t len);

static inline uint32_t mac_ld(const uint32_t *p)
{
	return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}

static inline void mac_st(uint32_t *p, uint32_t v)
{
	__atomic_store_n(p, v, __ATOMIC_RELEASE);
}

#include "dpdu.h"
#include "win_priv.h"
#include "word_priv.h"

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
/* data_wait.c: the block from `peer` received now was first sent that
 * long before, µs (<onrp/mac/data.h>, repeat_us). */
uint32_t mac_data_repeat_us(const struct onrp_mac *mac, uint32_t peer,
			    const struct onrp_phy_rx_info *rx);
/* pt_ra_plan.c: when a random access transmission begun now starts at the
 * earliest — the first position of the door the radio still reaches, as
 * many doors later (no backoff counted); 0: no door known. */
uint64_t mac_pt_ra_first(const struct onrp_mac *mac, uint64_t now, uint32_t doors);
/* ... for that: a transmission of the peer's process 0 was heard — its
 * payload failed, or (ok) it was taken; after the indication. */
void mac_harq_first(struct onrp_mac_harq_rx *h, const struct onrp_phy_rx_info *rx, bool ok);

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
void mac_ft_child_held(struct onrp_mac *mac, struct onrp_mac_child *c, bool held);
/* The header the child's next PDU gets (S1). */
uint8_t mac_ft_hdr_kind(const struct onrp_mac *mac, const struct onrp_mac_child *c);

/* ft_ra.c: what the door received (data from a child, else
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
/* A new slot for the association (a change of operating mode, E1), next occurrence on. */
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
/* The same for random access: a TB of n subslots; its length. */
int mac_pt_ul_tb_ra(struct onrp_mac *mac, uint32_t f, uint8_t n);
/* The TB was answered (ACK; in frame f) / NACKed or not answered. */
void mac_pt_ul_acked(struct onrp_mac *mac, uint32_t f);
void mac_pt_ul_nacked(struct onrp_mac *mac, bool rv0);
/* Open a PDU from the FT (T2, SDU up, release, HPC request): MAC_DL_*
 * or 0; *sdu: it carried one, or the broadcast window's IE —
 * either wants feedback. */
enum { MAC_DL_OPENED = 1, MAC_DL_DUP = 2 };
int mac_pt_dl_open(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx, uint64_t now,
		   bool *sdu);
/* pt_ra_data.c, pt_lis.c: the link has no allocation (associated)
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

void mac_pt_t2_record(struct onrp_mac *mac, uint16_t sn, uint8_t rv, uint32_t frame, uint8_t ul,
		      uint64_t t);
void mac_pt_t2_apply(struct onrp_mac *mac, const struct onrp_mac_time_corr *tc, uint64_t now);
/* The PT follows T2 only (associated, a fresh correction): no beacons. */
bool mac_pt_t2_follows(const struct onrp_mac *mac);
/* The grid is T2's and fresh: beacons then say what they carry, not
 * where the grid is (a router's, CB_M 0). */
bool mac_pt_t2_fresh(const struct onrp_mac *mac, uint64_t now);
/* T2 went stale: follow the Cluster Beacons again. */
void mac_pt_t2_tick(struct onrp_mac *mac, uint64_t now);
uint64_t mac_pt_t2_deadline(const struct onrp_mac *mac);
/* pt_harq.c: no uplink answered for loss.unanswered_after keep-alive
 * periods — lost (impl.). */
uint64_t mac_pt_ul_deadline(const struct onrp_mac *mac);
/* pt_loss.c: loss.max_missed answers in a row are missing; a Cluster
 * Beacon was missed while the answers keep the grid; an answer is missing
 * (true: its FT is gone). */
bool mac_pt_in_doubt(const struct onrp_mac *mac);
void mac_pt_loss_beacon(struct onrp_mac *mac, uint64_t now);
bool mac_pt_loss_missed(struct onrp_mac *mac, uint64_t now);
void mac_pt_ul_watch(struct onrp_mac *mac, uint64_t now);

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
