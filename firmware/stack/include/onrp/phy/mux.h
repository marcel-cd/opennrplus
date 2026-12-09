// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ PHY port: one radio, two users (plan 4.5). A router is a PT
 * towards its parent and an FT for its own children — two MAC instances
 * on one radio (TS 103 636-4 5.1: "A single RD can operate both in FT and
 * PT modes simultaneously"; doc/stack/mac.org, "Mesh"). The multiplexer
 * gives each user an instance of the port (struct onrp_phy) and puts
 * their operations on the one radio:
 *
 *  - Handles: each user chooses its own; the radio sees the
 *    multiplexer's, so the two cannot collide. Every event goes back to
 *    the user whose operation it belongs to, with that user's handle.
 *  - No arbitration (rule T3): the router's cell is planned around its
 *    PT's times (onrp_mac_ft_follow()), so the two never overlap. An
 *    operation that overlaps one of the other user — the radio's gap
 *    between operations included — is refused (-EBUSY) and counted: a
 *    bug, the tests require 0 — but for a router's first scan, before
 *    its cell plans anything, which tries and waits a frame when its
 *    PT's random access holds the radio (plan 4.5g). Between the
 *    operations of one user the radio decides, as with a single user.
 *  - One device: the radio's Network ID and carrier are shared, so is
 *    its Short RD ID (TS 103 636-4 4.2.3.3: one per RD) — user 0 sets
 *    it, a set by user 1 is ignored. The power profile stays the one the
 *    radio came up in once both users are attached (a change needs an
 *    idle radio).
 *  - HARQ: the radio has one responder; the multiplexer calls the one of
 *    the user whose RX operation received the header. The response grid
 *    (onrp_phy_harq_timing_set()) is the radio's — the FT's.
 *
 * Plain C. Users and radio events come from one thread; the responder
 * may run in an interrupt (nrf91: the modem's) and takes an entry for its
 * response: onrp_phy_mux_lock_set() gives the lock that keeps the
 * thread's changes of the table whole (Zephyr: irq_lock(); none: one
 * context, the simulator).
 */

#ifndef ONRP_PHY_MUX_H_
#define ONRP_PHY_MUX_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/phy.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_PHY_MUX_USERS 2U
/* Operations of both users with the radio at a time. */
#define ONRP_PHY_MUX_OPS   32U

struct onrp_phy_mux;

struct onrp_phy_mux_user {
	struct onrp_phy phy;  /* what the user calls; ctx = this */
	struct onrp_phy_mux *mux;
	uint8_t ix;
	bool up;              /* onrp_phy_init() called on it */
	onrp_phy_harq_responder_t harq_fn;
	void *harq_user;
};

struct onrp_phy_mux_op {
	bool used;
	bool cancelling;      /* cancelled; its OP_DONE is on the way */
	uint8_t user;
	uint32_t handle;      /* the caller's */
	uint32_t id;          /* the radio's */
	uint64_t from, end;   /* when it holds the radio; end 0: unknown (start "now") */
};

struct onrp_phy_mux_stats {
	uint32_t overlaps;    /* operations refused: the other user holds the time (a bug) */
	uint32_t full;        /* refused: ONRP_PHY_MUX_OPS in use */
	uint32_t stray;       /* radio events of no known operation, dropped */
};

typedef unsigned int (*onrp_phy_mux_lock_t)(void);
typedef void (*onrp_phy_mux_unlock_t)(unsigned int key);

struct onrp_phy_mux {
	struct onrp_phy *radio;
	onrp_phy_mux_lock_t lock;     /* NULL: one context */
	onrp_phy_mux_unlock_t unlock;
	bool radio_up;
	uint32_t next_id;
	struct onrp_phy_mux_user user[ONRP_PHY_MUX_USERS];
	struct onrp_phy_mux_op op[ONRP_PHY_MUX_OPS];
	struct onrp_phy_evt evt; /* the event being handed on */
	struct onrp_phy_mux_stats stats;
};

/* Set up over `radio` (not initialised yet: the first user's
 * onrp_phy_init() brings it up, with that user's configuration). */
void onrp_phy_mux_init(struct onrp_phy_mux *m, struct onrp_phy *radio);

/* User ix (0: the PT, it sets the Short RD ID; 1: the FT), or NULL. */
struct onrp_phy *onrp_phy_mux_user(struct onrp_phy_mux *m, unsigned int ix);

/* A radio its environment brought up itself (it keeps the radio's own
 * events, a tap say): its events to the multiplexer, mux = m. */
void onrp_phy_mux_radio_evt(struct onrp_phy *radio, const struct onrp_phy_evt *evt, void *mux);

/* The lock around the table's changes (see above), before the first use. */
void onrp_phy_mux_lock_set(struct onrp_phy_mux *m, onrp_phy_mux_lock_t lock,
			   onrp_phy_mux_unlock_t unlock);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_PHY_MUX_H_ */
