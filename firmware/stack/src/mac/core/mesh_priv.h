// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's mesh internals (doc/stack/mesh.org, rules E1,
 * A1, T3): a router's FT on its PT's grid, its reservations, the cost,
 * who routes. Part of assoc_priv.h (it uses its types); not an API.
 */

#ifndef ONRP_MAC_MESH_PRIV_H_
#define ONRP_MAC_MESH_PRIV_H_

/* A router's FT (ft_follow.c, rule T3): its PT is ready (associated, a
 * slot, a grid with a rate); how long to wait before asking again; its
 * beacons' phase after the parent's (frames); the plan — frame 0 (no
 * frame starting before `from`), reservations, Network Beacons, door —
 * 0 or -ENOSPC (no plan fits the slot: a leaf); the clock and route
 * renewed after every frame's work. */
bool mac_ft_follow_ready(const struct onrp_mac *mac);
uint64_t mac_ft_follow_wait(void);
uint32_t mac_ft_follow_phase(const struct onrp_mac *mac);
/* Rule N1 (ft_follow.c): drawn from the Long RD ID — the offset of a
 * router's frames to its parent's (ticks), its door's first phase to try
 * (a gateway's too), the Time to next its Association Request names. */
int32_t mac_ft_follow_delta(const struct onrp_mac *mac);
uint32_t mac_ft_door_start(const struct onrp_mac *mac);
uint32_t mac_ft_follow_ttn_us(const struct onrp_mac *mac);
/* Before a router's channel scan: its frames on the parent's grid and
 * its PT's times reserved, so the scan keeps them free (T3). */
void mac_ft_follow_prepare(struct onrp_mac *mac, uint64_t now);
int mac_ft_follow_begin(struct onrp_mac *mac, uint64_t from);
void mac_ft_follow_tick(struct onrp_mac *mac, uint64_t now);
/* mesh_cost.c (rule A1): a link's estimate from its FT's beacon; the
 * PT's measured link — a TB's transmissions counted, its cost; a node's
 * cost through an FT (measured: its own link, else the estimate), 254
 * at most, ONRP_MAC_ROUTE_COST_NONE without a route; whether it may say
 * it routes (E1). pt_select.c: a beacon within 6 dB of the quality line. */
uint8_t mac_link_estimate(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft);
void mac_pt_link_count(struct onrp_mac *mac, uint32_t transmissions);
uint8_t mac_pt_link_cost(const struct onrp_mac *mac);
uint16_t mac_pt_cost_through(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft,
			     bool measured);
bool mac_pt_can_route(const struct onrp_mac *mac);
bool mac_pt_ft_weak(const struct onrp_mac_ft_seen *c);

/* ft_resv_map.c: the PT's times in the cell's frames — the slot; one a
 * parent offers it, from the parent's frame first on; the parent's
 * Cluster Beacon window, in its frames first + j × cp. ft_resv.c: some
 * frame ≡ phase (mod period) has a reserved subslot in mask. */
struct onrp_mac_ft_resv mac_ft_resv_slot(const struct onrp_mac *mac);
struct onrp_mac_ft_resv mac_ft_resv_offer(const struct onrp_mac *mac,
					  const struct onrp_mac_res_alloc *r, uint32_t first);
struct onrp_mac_ft_resv mac_ft_resv_beacon(const struct onrp_mac *mac, uint32_t first, uint32_t cp);
/* The time around t the parent's beacon reservation leaves its PT: the
 * reserved subslots less the radio's gap and the margin each side. */
bool mac_ft_resv_room(const struct onrp_mac *mac, uint64_t t, uint64_t *lo, uint64_t *hi);
bool mac_ft_resv_meets(const struct onrp_mac *mac, uint32_t phase, uint32_t period, uint64_t mask);
/* The PT's slot meets `mask` of frame f / clashes with an allocation. */
bool mac_ft_resv_hit(const struct onrp_mac *mac, uint32_t f, uint64_t mask);
/* A whole-frame operation in f would meet a reservation (with the gap);
 * and in every frame from f on, by its PT's slot alone. */
bool mac_ft_resv_frame(const struct onrp_mac *mac, uint32_t f);
bool mac_ft_resv_slot_all(const struct onrp_mac *mac, uint32_t f);
/* The first last-minute scan k frames before frame 0: 2, a router's the
 * first such frame its PT does not use. */
uint32_t mac_ft_follow_pre_lms(const struct onrp_mac *mac);
bool mac_ft_resv_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a);
/* Reservation i meets span in some frame (every frame: Repetition 1). */
bool mac_ft_resv_span(const struct onrp_mac *mac, unsigned int i, uint64_t span);

/* The scan: candidates and choice (ft_scan.c), the measurement
 * (ft_scan_run.c). Frames per channel: 1, a router's first scan a
 * Cluster Beacon period. */
void mac_ft_scan_start(struct onrp_mac *mac, uint64_t now, bool rescan);
void mac_ft_scan_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
uint16_t mac_ft_scan_frames(const struct onrp_mac *mac);
/* A refused measurement starts a frame later, at most this often. */
#define MAC_SCAN_WAIT_FRAMES 50U
/* A router's first scan: at most 200 ms in one run, so what its PT plans
 * meanwhile waits no longer (impl.; a frame between runs is not measured,
 * the radio's gap: 1 in 21). */
#define MAC_SCAN_RUN_MAX     20U
/* A first scan (a router's, a gateway's) listens on the network's beacon
 * channel first (ft_scan_listen.c): set up with a scan's start; the next run of it with
 * the radio (false: none, or none any more); an event of the scan's while
 * it listens (true: it was the listening's). */
void mac_ft_scan_listen_begin(struct onrp_mac *mac);
bool mac_ft_scan_listen_next(struct onrp_mac *mac, uint64_t now);
bool mac_ft_scan_listen_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
void mac_ft_scan_next(struct onrp_mac *mac, uint64_t now);
void mac_ft_scan_finish(struct onrp_mac *mac, uint64_t now);
/* The scan found no frame to measure in (ft_quiet.c): a re-scan is left
 * out and due again later, a router's first scan waits and tries again on
 * its timer, MAC_SCAN_TRIES times in all (ft_scan.c); gave up: it waits
 * after the last of them, for its PT to give the role back (pt_route.c). */
void mac_ft_scan_no_frame(struct onrp_mac *mac, uint64_t now);
void mac_ft_scan_again(struct onrp_mac *mac, uint64_t now);
bool mac_ft_scan_gave_up(const struct onrp_mac *mac);
/* A router's first scan runs on its parent's grid: its PT claims its
 * time as while the cell runs (rule T3 a). */
bool mac_ft_scan_first(const struct onrp_mac *mac);

/* The beacon of `kind` for `frame` into buf, with Beacon Nonce `nonce`.
 * Returns the length or a negative errno. */
int mac_ft_beacon_build(const struct onrp_mac *mac, uint8_t kind, uint32_t frame,
			uint32_t nonce, uint8_t *buf, size_t cap);
/* The Network Beacon of `frame` for a start late_us into it (ft_nbc.c). */
int mac_ft_beacon_build_late(const struct onrp_mac *mac, uint32_t frame, uint32_t late_us,
			     uint32_t nonce, uint8_t *buf, size_t cap);
/* Its Network Beacon on beacon.network_channel too (ft_nbc.c): after the
 * one of frame f went to the PHY; its OP_DONE; a new grid. */
void mac_ft_nbc_send(struct onrp_mac *mac, uint32_t f);
void mac_ft_nbc_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* Above the beacons' and the broadcast window's sequence numbers. */
#define MAC_NBC_SEQ 0x800000U
/* The subslots it takes: one the radio listens in, then the beacon. */
#define MAC_NBC_SUBSLOTS (MAC_BEACON_AREA + 1U)

/* Frames a router child beacons in, from its Association Request (FT
 * Mode: Time to next, Cluster Beacon period; 6.4.2.4): its slot stays
 * out of them and the frame before them (rule T3). period 0: none. */
struct mac_frames {
	uint32_t phase;  /* the last of n frames */
	uint32_t period;
	uint8_t n;
};
bool mac_ft_alloc_meets(const struct onrp_mac_alloc *a, const struct mac_frames *f);
/* A router child's Cluster Beacon frames in ours and the frame before
 * (6.4.2.4: Time to next from the start of our Cluster Beacon before its
 * request, which came in frame `req`, to its beacon — any part of a frame
 * on, rule N1; ft_alloc.c). */
struct mac_frames mac_ft_router_beacons(const struct onrp_mac *mac, const struct mac_updu *u,
				       uint32_t req);

/* Routing (rule E1): ft_route.c — a child's request taken, the route IE
 * its answers carry (0 none, 1 route, 2 no longer), a new UL TB's
 * transmissions counted, the look for a child to make a router; pt_route.c
 * — the parent's route IE, telling the parent whether it routes, the
 * parent refusing that. */
void mac_ft_route_take(struct onrp_mac *mac, struct onrp_mac_child *c, const struct mac_updu *u);
uint8_t mac_ft_route_ie(const struct onrp_mac_child *c);
void mac_ft_route_channels(const struct onrp_mac *mac, struct onrp_mac_route_ie *r);
void mac_ft_link_count(struct onrp_mac_child *c, uint8_t rv);
void mac_ft_route_tick(struct onrp_mac *mac, uint64_t now);
void mac_pt_route_ie(struct onrp_mac *mac, const struct onrp_mac_route_ie *ie);
void mac_pt_mode_tick(struct onrp_mac *mac, uint64_t now);
/* pt_route.c: associated — an ask for the node its cell routed for. */
void mac_pt_route_again(struct onrp_mac *mac);
void mac_pt_mode_rejected(struct onrp_mac *mac, uint8_t cause, uint64_t now);
/* Its requests for the change went unanswered (pt_noresp.c). */
void mac_pt_mode_give_up(struct onrp_mac *mac, uint64_t now);

/* "Route for me" (pt_ask.c). Without a parent: the ask before the
 * search window at t on the current channel; returns when that window
 * may open. */
uint64_t mac_pt_ask(struct onrp_mac *mac, uint64_t now, uint64_t t, uint64_t until);
/* ... the time an ask may take before the window (0: none goes). */
uint64_t mac_pt_ask_lead(const struct onrp_mac *mac);
void mac_pt_ask_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* A member may listen always and pass asks on: it neither routes nor is
 * asked to (T3: else its FT has the radio's gaps). */
bool mac_pt_ask_listens(const struct onrp_mac *mac);
/* A broadcast its always-listening RX got. */
void mac_pt_ask_heard(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx);
/* FT: child c passed an ask on (its uplink). */
void mac_ft_route_ask(struct onrp_mac *mac, struct onrp_mac_child *c,
		      const struct onrp_mac_ask_ie *ask, uint64_t now);

/* An FT the PT may take as its parent (rule L1; pt_select.c). */
bool mac_pt_allowed(const struct onrp_mac *mac, const struct onrp_mac_ft_seen *c);

/* FT: a request from long_id (c: already its child) is refused by rule
 * L1 — its own parent, or a new child while it has no route. */
bool mac_ft_route_refuses(const struct onrp_mac *mac, const struct onrp_mac_child *c,
			  uint32_t long_id);

/* The next parent (pt_lost.c): the best allowed candidate not in skip
 * (bit i: cand[i]), or -1 (pt_select.c); keep the two after the chosen
 * one; a pass's channels from a random one, the backups' first in the
 * first pass after a loss; done with them and one is there; how long a
 * pass takes; the pause before the next pass. */
int mac_pt_pick(const struct onrp_mac *mac, uint32_t skip);
void mac_pt_backups_take(struct onrp_mac *mac, int chosen);
void mac_pt_search_order(struct onrp_mac *mac);
bool mac_pt_backups_done(const struct onrp_mac *mac);
/* Its parent had no room for it (a reject, a release): noted, and the
 * wait for a router there begins; whether it still waits (pt_lost.c). */
void mac_pt_no_room(struct onrp_mac *mac, uint64_t now);
bool mac_pt_waits(const struct onrp_mac *mac);
uint64_t mac_pt_search_pass(const struct onrp_mac *mac);
uint64_t mac_pt_search_pause(const struct onrp_mac *mac);

/* A router without a route (rule H1, ft_hold.c): the FT lets its
 * children go after mesh.orphan_hold_s; done with that; its PT then has
 * the node stop it (pt_route.c), checked each second — as it does an FT
 * whose first scan gave up (mac_ft_scan_gave_up()). */
void mac_ft_hold_tick(struct onrp_mac *mac, uint64_t now);
bool mac_ft_let_go_done(const struct onrp_mac *mac, uint64_t now);
void mac_pt_orphan_tick(struct onrp_mac *mac, uint64_t now);
uint64_t mac_pt_orphan_wake(const struct onrp_mac *mac, uint64_t now);

/* PT: a Resource Allocation IE it can use as its slot; its UL part's
 * length in subslots (the DL part's too); its first frame, for one that
 * came in frame f of SFN sfn: the next with the SFN it names; its slot
 * from one that came in frame f (false: not usable); one from a DL — a
 * move (pt_move.c). */
bool mac_pt_alloc_usable(const struct onrp_mac_res_alloc *r);
uint8_t mac_pt_alloc_len(const struct onrp_mac_res_alloc *r);
uint32_t mac_pt_alloc_first(const struct onrp_mac_res_alloc *r, uint32_t f, uint8_t sfn);
bool mac_pt_alloc_take(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f);
void mac_pt_alloc_moved(struct onrp_mac *mac, const struct onrp_mac_res_alloc *r, uint32_t f,
			uint64_t now);

/* RSSI-2 within 6 dB of the quality line of MinQuality code min_quality
 * (pt_select.c). */
bool mac_rssi_weak(uint8_t min_quality, int16_t rssi_2);
/* FT: moving a child's slot (ft_move.c, rule T3 c, the repair -4
 * 5.4.3): a new one, the old one served too until it is heard in the new
 * one (moved); an uplink in its slot failed or came again (bad), or came
 * clean. */
/* ft_chmove.c, pt_chmove.c: a cell changes its channel (rule F1). The
 * carrier of the FT's frame f; whether a measured channel is loaded
 * (5.1.2); the announcement into a Cluster Beacon IE of a packet off_us
 * into frame f (false: none); start one; the frame work reached f; a
 * re-scan ended (best: the best other channel, cur: its own); a child's
 * first answers name the channel before DL data. */
uint16_t mac_ft_carrier(const struct onrp_mac *mac, uint32_t f);
bool mac_ft_chan_loaded(const struct onrp_mac_chan *c);
bool mac_ft_chmove_ie(const struct onrp_mac *mac, uint32_t f, uint32_t off_us,
		      struct onrp_mac_cluster_beacon *cb);
int mac_ft_chmove_start(struct onrp_mac *mac, uint16_t carrier, const char *why);
void mac_ft_chmove_tick(struct onrp_mac *mac, uint32_t f, uint64_t now);
void mac_ft_chmove_scanned(struct onrp_mac *mac, const struct onrp_mac_chan *best,
			   const struct onrp_mac_chan *cur);
bool mac_ft_chmove_first(const struct onrp_mac *mac, const struct onrp_mac_child *c);
/* ft_beacon.c: the Cluster Beacon IE and the Random Access Resource IE of
 * frame f (a beacon, or an answer off_us into it). */
void mac_ft_cb_ie(const struct onrp_mac *mac, uint32_t f, uint32_t off_us,
		  struct onrp_mac_ie_val *v);
void mac_ft_rach_ie(const struct onrp_mac *mac, uint32_t f, struct onrp_mac_ie_val *v);
/* The PT: its FT's Cluster Beacon IE (a beacon, or by unicast) in a packet
 * that started at t0; the carrier of an operation at t; the timer. */
void mac_pt_chmove_take(struct onrp_mac *mac, const struct onrp_mac_cluster_beacon *cb,
			uint64_t t0);
uint16_t mac_pt_carrier(const struct onrp_mac *mac, uint64_t t);
void mac_pt_chmove_tick(struct onrp_mac *mac, uint64_t now);
int mac_ft_move(struct onrp_mac *mac, struct onrp_mac_child *c, const char *why);
void mac_ft_moved(struct onrp_mac *mac, struct onrp_mac_child *c);
void mac_ft_slot_quality(struct onrp_mac *mac, struct onrp_mac_child *c, bool bad, int16_t rssi_2);

/* Rule T3 a (ft_claim.c): time the PT of a router claims from its FT while
 * the cell runs — a window or random access — in [from, until), at least
 * min long (min = until - from: all of it); false: none free. The
 * subslots claimed or reserved (slot: its PT's slot too) in frame f; what
 * the cell uses there (ft_busy.c) — for a claim, for a try of its PT's,
 * for its PT's RX in the parent's broadcast window. */
enum mac_claim { MAC_CLAIM_WIN = 0, MAC_CLAIM_RA = 1 };
bool mac_ft_claim(struct onrp_mac *mac, int kind, uint64_t from, uint64_t until, uint64_t min,
		  uint64_t *t0, uint64_t *t1);
void mac_ft_claim_end(struct onrp_mac *mac, int kind);
/* A new slot (its phase) meets a claim still to come: not usable (T3 a);
 * what its PT holds while the FT does not run. */
bool mac_ft_claim_meets(const struct onrp_mac *mac, const struct onrp_mac_alloc *a);
void mac_ft_claim_note(struct onrp_mac *mac, int kind, uint64_t t0, uint64_t t1);
uint64_t mac_ft_claim_mask(const struct onrp_mac *mac, uint32_t f);
uint64_t mac_ft_resv_mask(const struct onrp_mac *mac, uint32_t f, bool slot);
enum mac_busy { MAC_BUSY_ALL, MAC_BUSY_TRY, MAC_BUSY_WIN };
uint64_t mac_ft_busy(const struct onrp_mac *mac, uint32_t f, enum mac_busy view);
/* A router's PT claims time from its cell (T3 a); one without a cell has
 * the radio to itself: [from, until] as asked. */
static inline bool mac_pt_cell_claim(struct onrp_mac *mac, int kind, uint64_t from, uint64_t until,
				     uint64_t min, uint64_t *t0, uint64_t *t1)
{
	if (MAC_CELL(mac) == NULL) {
		*t0 = from;
		*t1 = until;
		return true;
	}
	return mac_ft_claim(MAC_CELL(mac), kind, from, until, min, t0, t1);
}

/* A node's registration with the sink (mesh_sr.c, rule D1): the PT's
 * tick and its wake. */
void mac_pt_sr_tick(struct onrp_mac *mac, uint64_t now);
uint64_t mac_pt_sr_wake(const struct onrp_mac *mac);

#include "parent_priv.h"

/* PT of a router (pt_claim.c): its cell runs and it is not on its slot
 * with a parent — its windows are claimed; a claim, or (no claims) all of
 * [from, until). */
bool mac_pt_claims(const struct onrp_mac *mac);
bool mac_pt_claim(struct onrp_mac *mac, int kind, uint64_t from, uint64_t until, uint64_t min,
		  uint64_t *t0, uint64_t *t1);

/* A router's FT (ft_follow.c): its parent's Cluster Beacon period in
 * frames; its Route Info (no route without a parent, L1). */
uint32_t mac_ft_parent_period(const struct onrp_mac *pt);
void mac_ft_route_update(struct onrp_mac *mac, uint64_t now);

/* A router's cell kept through a new parent or a new slot (ft_plan.c,
 * rule T3 b, c); planning failed: it lets its children go (ft_hold.c).
 * Whether it could be planned around that FT's times — its Cluster
 * Beacons, a: and the slot its answer gives (NULL: not known yet). */
int mac_ft_follow_replan(struct onrp_mac *mac, uint64_t now);
bool mac_ft_plan_fits(struct onrp_mac *mac, const struct onrp_mac_ft_seen *t,
		      const struct onrp_mac_pt_answer *a);
void mac_ft_let_go(struct onrp_mac *mac, uint64_t now);
/* A moving child's old slot meets [lo, hi) — the PT skips its own
 * occurrence there (rule T3 c, ft_move.c). */
bool mac_ft_moving_meets(const struct onrp_mac *mac, uint64_t lo, uint64_t hi);

#endif /* ONRP_MAC_MESH_PRIV_H_ */
