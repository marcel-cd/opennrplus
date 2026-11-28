// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — instance-based, event-driven, plain C, no OS
 * (doc/architecture.md, "Functional core, thin shell").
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
 * 4.2d behaviour (doc/stack/mac.md):
 *  - FT: channel selection by background scan (TS 103 636-4 5.1.2), or
 *    radio.channel; then Cluster Beacons (with the Random Access
 *    Resource IE) and Network Beacons at slot 0 of its frame grid,
 *    plain text (S1), periods from the configuration (C2).
 *  - PT: searches every candidate channel for beacons of its network
 *    (5.1.4), picks the FT (A1), takes its frame grid from the Cluster
 *    Beacon and keeps it while it receives them. No association yet.
 * Indications and status: <onrp/mac/ind.h>.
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
};

/* ---- Instance --------------------------------------------------------------- */

/* Set up an instance; cfg == NULL: the defaults. Does not touch the
 * PHY. Also resets a stopped instance to a new role / identity. */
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

/* FT: the Route Info IE its beacons carry (cl. 6.4.3.2). Default: sink
 * = own Long RD ID, cost 0 (the gateway is the sink); a router sets its
 * parent's route (4.5). */
int onrp_mac_ft_route_set(struct onrp_mac *mac, uint32_t sink, uint8_t cost);

/* State, identities, grid and counters. */
int onrp_mac_status_get(const struct onrp_mac *mac, struct onrp_mac_status *st);

/* PT: our time of the frame start `frames` frames after the last
 * Cluster Beacon received (its STF), on the drift-corrected grid.
 * -EAGAIN if not synced. */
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
