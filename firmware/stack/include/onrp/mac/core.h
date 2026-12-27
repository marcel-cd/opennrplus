// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — instance-based, event-driven, plain C, no OS
 * (doc/architecture.org, "Functional core, thin shell").
 *
 *   inputs   onrp_mac_on_phy_evt()   every event of the instance's PHY
 *            onrp_mac_on_timer()     the timer the core asked for expired
 *            onrp_mac_start() / _stop() / _config_set()   upper layer
 *   outputs  PHY operations (env->phy), timer requests, indications
 *            and logs — all through struct onrp_mac_env, which the shell
 *            provides (Zephyr: <onrp/mac/zephyr.h>; the simulator).
 *
 * The shell calls the inputs one at a time (never concurrently, never
 * from inside an env callback) and owns the PHY's event callback.
 *
 * Behaviour (doc/stack/mac.org):
 *  - FT: channel selection by background scan (TS 103 636-4 5.1.2), or
 *    radio.channel; then Cluster Beacons (with the Random Access
 *    Resource IE) and Network Beacons at slot 0 of its frame grid,
 *    plain text (S1), periods from the configuration (C2). A
 *    last-minute scan (5.1.3) keeps busy subslots out of the door and
 *    the allocations; the door is received, Association Requests are
 *    answered in the same frame (5.8.5) with a Resource Allocation (R1).
 *  - PT: searches every candidate channel for beacons of its network
 *    (5.1.4), picks the FT (A1), takes its frame grid from the Cluster
 *    Beacon and keeps it while it receives them; then associates over
 *    random access (5.3, 5.8.4), MAC security mode 1 (S1).
 *  - Both, associated: data on the allocation with HARQ (5.4.3,
 *    5.5), the FT's answer sealed in advance with the time correction
 *    (T2), the link HPC (S1), keep-alive and loss (5.8.7); the PT keeps
 *    its grid by T2 and follows no beacons (CB_M = 1).
 * Indications and status: <onrp/mac/ind.h>, <onrp/mac/assoc.h>,
 * <onrp/mac/data.h>.
 */

#ifndef ONRP_MAC_CORE_H_
#define ONRP_MAC_CORE_H_

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/config.h>
#include <onrp/mac/hdr.h>
#include <onrp/mac/ind.h>
#include <onrp/mac/state.h>
#include <onrp/mac/win.h>
#include <onrp/mac/xfer.h>
#include <onrp/phy.h>

#ifdef __cplusplus
extern "C" {
#endif

enum onrp_mac_log_level {
	ONRP_MAC_LOG_ERR,
	ONRP_MAC_LOG_WRN,
	ONRP_MAC_LOG_INF,
	ONRP_MAC_LOG_DBG,
};

/* ---- Environment (provided by the shell) ------------------------------------- */

struct onrp_mac_env {
	/* The radio; initialised by the shell, its events go to
	 * onrp_mac_on_phy_evt(). */
	struct onrp_phy *phy;
	/* Passed to every callback below. */
	void *ctx;
	/* Current stack time (the PHY's clock). Called often: must be
	 * cheap and must not run behind the PHY's clock by more than
	 * `margin`. */
	uint64_t (*now)(void *ctx);
	/* Call onrp_mac_on_timer() at stack time `at` (or as soon as
	 * possible after it). One timer per instance: a new start replaces
	 * the pending one. */
	void (*timer_start)(void *ctx, uint64_t at);
	void (*timer_stop)(void *ctx);
	/* 32 random bits. */
	uint32_t (*random)(void *ctx);
	/* A log line (no trailing newline). May be NULL. */
	void (*log)(void *ctx, enum onrp_mac_log_level lvl, const char *fmt, va_list ap);
	/* An indication to the upper layer; the data is valid during the
	 * call only. May be NULL. */
	void (*indicate)(void *ctx, const struct onrp_mac_ind *ind);
	/* How late the shell may run an input after the time it stands for
	 * (event delivery, timer expiry), in ticks; the core adds it to
	 * every scheduling lead. */
	uint32_t margin;
	/* The network's fixed settings: on Zephyr from the
	 * settings file, in the simulator from the test. Read, never
	 * changed; onrp_mac_init() refuses ones that do not fit. */
	struct onrp_mac_fixed fixed;
};

/* ---- Instance --------------------------------------------------------------- */

/* The memory of an instance's roles, the caller's for the instance's
 * life: ft for an FT (a cell's state, its children), pt for a PT (its
 * search and its link to a parent); NULL for a role it never takes.
 * Before the first onrp_mac_init(); every later one keeps it. */
void onrp_mac_mem_set(struct onrp_mac *mac, struct onrp_mac_ft_state *ft,
		      struct onrp_mac_pt_state *pt);

/* Set up an instance; cfg == NULL: the defaults. Does not touch the
 * PHY. Also resets a stopped instance to a new role / identity.
 * -EINVAL also when the role has no memory (onrp_mac_mem_set()). */
int onrp_mac_init(struct onrp_mac *mac, const struct onrp_mac_env *env,
		  enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg);

/* Upper-layer requests. start: random Short RD ID (4.2.3.3), then the
 * role's behaviour; stop: cancel everything (late events are ignored). */
int onrp_mac_start(struct onrp_mac *mac);
int onrp_mac_stop(struct onrp_mac *mac);
/* Apply a new network configuration at runtime (C2); -EINVAL leaves the
 * old one in place. FT: the next Cluster Beacon still comes where the
 * last one promised (its period field), the new periods apply from
 * there; radio.channel applies at the next start. */
int onrp_mac_config_set(struct onrp_mac *mac, const struct onrp_mac_cfg *cfg);

/* FT: the Route Info IE of its beacons and of its sealed answers, where
 * its children take it from (cl. 6.4.3.2; S1). Default: sink = own Long
 * RD ID, cost 0 (the gateway is the sink); a router sets its parent's
 * route. */
int onrp_mac_ft_route_set(struct onrp_mac *mac, uint32_t sink, uint8_t cost);

/* A router: `ft` runs its cell on `pt`'s parent grid — rate
 * and phase, its first beacon once `pt` is associated — and keeps `pt`'s
 * slot free; `pt` asks its parent as a router (Association Request with
 * FT Mode, TS 103 636-4 6.4.2.4) once `ft` has its channel. Both on one
 * radio through <onrp/phy/mux.h>, `pt` first. Call after onrp_mac_init()
 * of both, before the start of `ft`. 0 or -EINVAL. */
int onrp_mac_ft_follow(struct onrp_mac *ft, struct onrp_mac *pt);

/* State, identities, grid and counters. */
int onrp_mac_status_get(const struct onrp_mac *mac, struct onrp_mac_status *st);

/* MAC security mode 1 keys (S1; pre-shared until CoJP delivers them,
 * J1), expanded at once. Call after onrp_mac_init(); without keys and
 * with security.mode 1 a PT does not associate and an FT drops secured
 * PDUs. 0 or -EINVAL. */
int onrp_mac_keys_set(struct onrp_mac *mac, const uint8_t cipher_key[16],
		      const uint8_t integrity_key[16]);

/* Rekey (K2, cl. 6.4.3.1: "increase of the key index by one when taking
 * a new key in use"). The MAC holds two key pairs by Key Index (0..3):
 * it seals with one, opens with both — by the Key Index a Security Info
 * IE names, else (data on the link's HPC) the sealing one first.
 * onrp_mac_keys_set() is Key Index 0 alone. */
/* A pair under index: replaces the one under it, else the one not
 * sealing. 0 or -EINVAL. */
int onrp_mac_keys_add(struct onrp_mac *mac, uint8_t index, const uint8_t cipher_key[16],
		      const uint8_t integrity_key[16]);
/* Seal with the pair under index from now on. -ENOENT: none under it. */
int onrp_mac_keys_use(struct onrp_mac *mac, uint8_t index);
/* Wipe the pair under index; -EBUSY for the sealing one, -ENOENT none. */
int onrp_mac_keys_drop(struct onrp_mac *mac, uint8_t index);
/* The Key Index sealing, or -ENOENT without keys. */
int onrp_mac_keys_index(const struct onrp_mac *mac);

/* The node's own cost (mesh.own_cost, rule A1): set by its
 * application, which knows why — added to its cost as a router; 255: it
 * never routes. Default 0. */
int onrp_mac_own_cost_set(struct onrp_mac *mac, uint8_t cost);
/* PT of a node that may route (E1): a node (Long RD ID) its cell routed
 * for, 0 none. Kept while the cell stops with the parent's loss; 0 when
 * the cell gives the role back for lack of children. At its next
 * association the PT passes on an ask for it, so the parent makes
 * it a router again at once — its children are back after a restart of
 * it, or of its parent, without asking first. The node keeps it across
 * its own restarts. */
int onrp_mac_routed_for_set(struct onrp_mac *mac, uint32_t long_id);
uint32_t onrp_mac_routed_for(const struct onrp_mac *mac);
/* PT: the last parent (Long RD ID) that answered it with a valid seal, 0
 * none. After an FT that gave no such answer, and on a member's way back
 * in (K2), the PT takes it before one it does not know. Kept over a stop,
 * not over onrp_mac_init(): the node hands it on. -EINVAL: mac NULL. */
int onrp_mac_proven_set(struct onrp_mac *mac, uint32_t long_id);
uint32_t onrp_mac_proven(const struct onrp_mac *mac);
/* FT: its CDC's Application Sequence Number (-5 Annex C); 0:
 * none (impl.). It goes to each child in the Route Info IE of the answers
 * to its uplinks, never in a beacon (C1: there the field is 0). Kept
 * across a stop and start. */
int onrp_mac_app_seq_set(struct onrp_mac *mac, uint8_t seq);
uint8_t onrp_mac_app_seq(const struct onrp_mac *mac);
/* PT: its parent's Application Sequence Number and sink as an answer to
 * its uplink last said them (the FT sends its Route Info IE there); 0
 * until one came. A beacon's number is not read (C1). */
uint8_t onrp_mac_parent_app_seq(const struct onrp_mac *mac, uint32_t *sink);
/* PT: power constrained — Power Const in its Association Request (-4
 * 6.4.2.4); the FT's airtime profile may give it a sparser link.
 * Why (a battery, say) is the application's. */
int onrp_mac_power_constrained_set(struct onrp_mac *mac, bool on);
/* PT: a pass that found nothing is followed by the next at once, never
 * by a pause — a device on mains has nothing to save; off (the start):
 * pauses up to mesh.search_pause_max_s (rule N1). Why is the
 * application's. */
int onrp_mac_search_on_set(struct onrp_mac *mac, bool on);

/* PT: a pledge — it has no keys yet and associates without MAC
 * security, whatever security.mode says; the FT takes it if it has room
 * for one (join.max_pledges) and lets only the join traffic through. Set
 * before the start; off again (with keys) for the secured start after
 * the join. */
int onrp_mac_pledge_set(struct onrp_mac *mac, bool on);
/* Development: an FT (Long RD ID) the PT never takes as its
 * parent — boards on one desk all hear each other; 0: none;
 * ONRP_MAC_LONG_ID_BROADCAST: no gateway (an FT that is its Route Info's
 * sink), however many it hears. Not on air, no setting of the network. */
int onrp_mac_pt_ignore_set(struct onrp_mac *mac, uint32_t long_id);
/* PT, a pledge (J1): the networks it searches. any: every
 * network that announces joining, not only the PHY's Network ID — while
 * searching the PHY receives without the Short Network ID filter, and
 * the PT takes the chosen FT's Network ID (onrp_phy_network_id_set());
 * exclude: networks it skips (TS 103 636-4 5.1.4: ones it failed to
 * authenticate with). Set after onrp_mac_init(), before the start
 * (struct onrp_mac_pledge_search: onrp/mac/state.h). */
int onrp_mac_pledge_search_set(struct onrp_mac *mac, const struct onrp_mac_pledge_search *s);
/* The link to `peer` (FT: a child's Long RD ID; PT: ignored) is such a
 * join link: no MAC security although the network uses it. */
bool onrp_mac_link_pledge(const struct onrp_mac *mac, uint32_t peer);
/* FT: the member `long_id` routes — its Association Request said FT
 * Mode (6.4.2.4), so it may send others' uplinks. Never a pledge: its
 * plain request can claim anything (J1). */
bool onrp_mac_child_routes(const struct onrp_mac *mac, uint32_t long_id);
/* FT: long_id is an associated member (-5 5.2.8.3), not a pledge; ms
 * since its last PDU (UINT32_MAX: no member); its members in FT mode, up
 * to max of them into ids (the downlink's flooding). */
bool onrp_mac_child_is(const struct onrp_mac *mac, uint32_t long_id);
uint32_t onrp_mac_child_silent_ms(const struct onrp_mac *mac, uint32_t long_id);
int onrp_mac_child_routers(const struct onrp_mac *mac, uint32_t *ids, int max);

/* FT: joining open (rule J1) for `seconds` from now, or
 * ONRP_MAC_JOIN_UNTIL_CLOSED; 0 closes. While open its beacons carry the
 * Joining Information IE (TS 103 636-4 6.4.3.17) with the CoJP endpoint
 * and a plain Association Request may become a pledge (join.max_pledges);
 * while closed it is refused ("non-secured"), and pledges already there
 * keep their join link (join.pledge_time_s). Closed after init; kept
 * across a stop and start. */
#define ONRP_MAC_JOIN_UNTIL_CLOSED UINT32_MAX
int onrp_mac_join_open(struct onrp_mac *mac, uint32_t seconds);
/* FT: the seconds joining stays open (rounded up), 0 when closed,
 * ONRP_MAC_JOIN_UNTIL_CLOSED when open until closed. */
uint32_t onrp_mac_join_left_s(const struct onrp_mac *mac);

/* A router's data service has no room for more to pass on (rule H1):
 * "memory full" (RD Status IE, -4 6.4.3.13) while so — its FT in every
 * answer, its children hold their SDUs back; its PT in every uplink, and
 * one at the next occasion when it changes: its parent holds the
 * downlinks for it. */
int onrp_mac_memory_full_set(struct onrp_mac *mac, bool full);

/* PT: leave its parent and search — a loop (rule L1, 4: the data
 * service saw its own uplink come back). -EALREADY: not associated. */
int onrp_mac_parent_leave(struct onrp_mac *mac);

/* PT: associate once synced (on, the default) or not. Off while
 * associated sends an Association Release over random access (5.8.6). */
int onrp_mac_pt_assoc_set(struct onrp_mac *mac, bool on);

/* One wake-up for the layer above (the data service's QoS 1 timers): an
 * ONRP_MAC_IND_WAKE once the MAC's clock has reached `at` (its ticks; 0:
 * none). It rides on the MAC's own timer — no second one, nothing
 * periodic. A later call replaces the time; a stop forgets it. */
void onrp_mac_wake_at(struct onrp_mac *mac, uint64_t at);

/* FT: its cell changes to `carrier` without a break (rule F1), 0: to the
 * best other channel of a scan it runs now. Announced for
 * mesh.channel_lead_s, then every child that heard it changes with it.
 * A scan that finds no whole frame without work of the cell's own is left
 * out: nothing changes, counted in the status (scan_skip), and it can be
 * asked for again. -EALREADY one is under way, -EINVAL not a running FT. */
int onrp_mac_ft_channel_move(struct onrp_mac *mac, uint16_t carrier);

/* FT: release a child (5.8.6). The Association Release goes into its
 * next DL listen occurrence; the child is removed once it was sent.
 * -ENOENT: no such child. */
int onrp_mac_ft_release(struct onrp_mac *mac, uint32_t child_long_id, uint8_t cause);

/* FT: the i-th child (0, 1, …); -ENOENT past the last. */
int onrp_mac_child_get(const struct onrp_mac *mac, unsigned int i,
		       struct onrp_mac_child_info *out);

/* PT: our time of the frame start `frames` frames after the grid's
 * anchor (the last Cluster Beacon received, its STF, or the last T2
 * anchor), on the drift-corrected grid. -EAGAIN if not synced. */
int onrp_mac_pt_frame_time(const struct onrp_mac *mac, uint32_t frames, uint64_t *t);

/* Inputs from the shell. */
void onrp_mac_on_phy_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
void onrp_mac_on_timer(struct onrp_mac *mac);

static inline const struct onrp_mac_stats *onrp_mac_stats(const struct onrp_mac *mac)
{
	return &mac->stats;
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_CORE_H_ */
