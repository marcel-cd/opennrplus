// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC core's mesh internals (plan 4.5; doc/stack/mesh.md, rules E1,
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

/* ft_resv.c: the PT's times in the cell's frames — the slot, the
 * parent's Cluster Beacon window (parent period cp); some frame
 * ≡ phase (mod period) has a reserved subslot in mask. */
struct onrp_mac_ft_resv mac_ft_resv_slot(const struct onrp_mac *mac);
struct onrp_mac_ft_resv mac_ft_resv_beacon(const struct onrp_mac *mac, uint32_t cp);
bool mac_ft_resv_meets(const struct onrp_mac *mac, uint32_t phase, uint32_t period, uint64_t mask);
/* The PT's slot meets `mask` of frame f / clashes with an allocation. */
bool mac_ft_resv_hit(const struct onrp_mac *mac, uint32_t f, uint64_t mask);
/* The first last-minute scan k frames before frame 0: 2, a router's the
 * first such frame its PT does not use. */
uint32_t mac_ft_follow_pre_lms(const struct onrp_mac *mac);
bool mac_ft_resv_clash(const struct onrp_mac *mac, const struct onrp_mac_alloc *a);

void mac_ft_scan_start(struct onrp_mac *mac, uint64_t now, bool rescan);
void mac_ft_scan_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* The beacon of `kind` for `frame` into buf, with Beacon Nonce `nonce`.
 * Returns the length or a negative errno. */
int mac_ft_beacon_build(const struct onrp_mac *mac, uint8_t kind, uint32_t frame,
			uint32_t nonce, uint8_t *buf, size_t cap);

/* Frames a router child beacons in, from its Association Request (FT
 * Mode: Time to next, Cluster Beacon period; 6.4.2.4): its slot stays
 * out of them and the frame before them (rule T3). period 0: none. */
struct mac_frames {
	uint32_t phase;
	uint32_t period;
};
bool mac_ft_alloc_meets(const struct onrp_mac_alloc *a, const struct mac_frames *f);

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
void mac_pt_mode_rejected(struct onrp_mac *mac);

/* "Route for me" (4.5b, pt_ask.c). Without a parent: the ask before the
 * search window at t on the current channel; returns when that window
 * may open. */
uint64_t mac_pt_ask(struct onrp_mac *mac, uint64_t now, uint64_t t);
void mac_pt_ask_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* A member may listen always and pass asks on: it neither routes nor is
 * asked to (T3: else its FT has the radio's gaps). */
bool mac_pt_ask_listens(const struct onrp_mac *mac);
/* A broadcast its always-listening RX got. */
void mac_pt_ask_heard(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx);
/* FT: child c passed an ask on (its uplink). */
void mac_ft_route_ask(struct onrp_mac *mac, struct onrp_mac_child *c,
		      const struct onrp_mac_ask_ie *ask, uint64_t now);

#endif /* ONRP_MAC_MESH_PRIV_H_ */
