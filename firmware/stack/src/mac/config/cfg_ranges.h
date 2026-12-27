// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The safe ranges of the runtime keys (doc/architecture.org
 * C2): no value in them breaks a running network. The one place for
 * them: onrp_mac_cfg_validate() checks a configuration against them
 * (cfg_defaults.c), the Zephyr build the settings file's initial values
 * (src/conf/conf_check.c). X(SYMBOL, field, min, max): SYMBOL names the
 * Kconfig.conf setting (CONFIG_ONRP_CFG_<SYMBOL>), field the key
 * ("rach.every_frames"). The keys with coded values (beacon periods,
 * countToTrigger, quality, rejectTime, ULPeriod) are checked against
 * their TS 103 636-4 code tables in cfg_defaults.c; so are the values
 * that do not go together.
 */

#ifndef ONRP_MAC_CFG_RANGES_H_
#define ONRP_MAC_CFG_RANGES_H_

#include <onrp/mac/assoc.h> /* ONRP_MAC_CHILD_LIMIT */

/* What a cell plans in whole frames must leave frames free (C2). Found
 * with the simulator: with each of the first three no node linked, with
 * the last none behind a router.
 *  - A Cluster Beacon every 10 ms (Table 6.4.2.2-1, one frame) is one in
 *    every frame: none is left for the last-minute scan (TS 103 636-4
 *    5.1.3), the door is never announced, and no scan finds a frame
 *    (ft_quiet.c). The shortest period taken is 50 ms.
 *  - A Network Beacon every 50 ms: each beacon brings a new Beacon Nonce
 *    and a parent accepts the last three (ft.c), 150 ms — less than a
 *    request takes that waits for the door and is sent a second time.
 *    The shortest period taken is 100 ms.
 *  - The door (rach.every_frames) no more often than every third frame:
 *    with 1 every frame is a door frame, with 2 a door frame or the frame
 *    after it, where the answers go (5.3.4) and no slot may lie
 *    (ft_alloc.c).
 *  - With routers (mesh.routers_per_parent above 0) the door's period is a
 *    multiple of ONRP_CFG_DOOR_GRID frames. A router's door needs a frame
 *    phase in which neither its PT's slot nor its parent's Cluster Beacon
 *    ever comes (ft_plan.c), and two periods stay apart for good only
 *    where they share a factor (alloc.c). The stack's router slot comes
 *    every 10 frames and every beacon period of Table 6.4.2.2-1 is a
 *    multiple of 5: a multiple of 5 always leaves a phase. A factor of 2
 *    leaves two, and slot and beacon took both in half the networks tried
 *    (4, 8, 12, 16); without a common factor no router got a cell (3, 7,
 *    9). */
#define ONRP_CFG_CB_PERIOD_MIN_MS 50
#define ONRP_CFG_NB_PERIOD_MIN_MS 100
#define ONRP_CFG_DOOR_GRID        5

/* Safe (C2): a child is dropped after 3 silent UL periods at the
 * earliest, a link lost after 2 missed appointments; TX power 0..23 dBm
 * (Table 6.2.1-3a goes down to -40: a network of a few metres). */
#define ONRP_CFG_RANGES(X)                                                                         \
	X(BEACON_NETWORK_CHANNEL, beacon.network_channel, 0, 0x1FFF)                               \
	X(RACH_EVERY_FRAMES, rach.every_frames, 3, 255)                                            \
	X(RACH_CW_MIN_SIG, rach.cw_min_sig, 0, 7)                                                  \
	X(RACH_CW_MAX_SIG, rach.cw_max_sig, 0, 7)                                                  \
	X(ASSOC_MAX_CHILDREN, assoc.max_children, 1, ONRP_MAC_CHILD_LIMIT)                         \
	X(MESH_ROUTERS_PER_PARENT, mesh.routers_per_parent, 0, 8)                                  \
	X(MESH_ROUTER_MAX_COST, mesh.router_max_cost, 8, 254)                                      \
	X(MESH_COST, mesh.cost, 0, 1)                                                              \
	X(MESH_ROUTER_IDLE_S, mesh.router_idle_s, 60, 65535)                                       \
	X(MESH_ORPHAN_HOLD_S, mesh.orphan_hold_s, 0, 600)                                          \
	X(MESH_CHANNEL_LEAD_S, mesh.channel_lead_s, 4, 600)                                        \
	X(MESH_SEARCH_PAUSE_MAX_S, mesh.search_pause_max_s, 0, 86400)                              \
	X(MESH_SCAN_INTERVAL_S, mesh.scan_interval_s, 0, 65535)                                    \
	X(MESH_MOVE_GAIN, mesh.move_gain, 1, 254)                                                  \
	X(MESH_MOVE_AFTER_S, mesh.move_after_s, 60, 65535)                                         \
	X(MESH_SOURCE_ROUTING, mesh.source_routing, 0, 1)                                          \
	X(JOIN_MAX_PLEDGES, join.max_pledges, 0, 255)                                              \
	X(JOIN_PLEDGE_TIME_S, join.pledge_time_s, 1, 65535)                                        \
	X(JOIN_WINDOW_S, join.window_s, 1, 65535)                                                  \
	X(JOIN_SESSION_S, join.session_s, 1, 65535)                                                \
	X(JOIN_RETRY_AFTER_S, join.retry_after_s, 1, 65535)                                        \
	X(JOIN_REPLY_S, join.reply_s, 1, 65535)                                                    \
	X(JOIN_ATTEMPTS, join.attempts, 1, 255)                                                    \
	X(JOIN_SEARCH_S, join.search_s, 1, 65535)                                                  \
	X(REKEY_RETRY_S, rekey.retry_s, 1, 65535)                                                  \
	X(REKEY_SWITCH_S, rekey.switch_s, 1, 65535)                                                \
	X(REKEY_GRACE_S, rekey.grace_s, 1, 65535)                                                  \
	X(KEEPALIVE_FORGET_AFTER, keepalive.forget_after, 3, 255)                                  \
	X(RADIO_TX_POWER_DBM, radio.tx_power_dbm, 0, 23)                                           \
	X(RADIO_CHANNEL, radio.channel, 0, 0x1FFF)                                                 \
	X(HARQ_MAX_RETX, harq.max_retx, 0, 15)                                                     \
	X(T2_GUARD_US, t2.guard_us, 5, 500)                                                        \
	X(T2_FALLBACK_AFTER, t2.fallback_after, 1, 255)                                            \
	X(LOSS_MAX_MISSED, loss.max_missed, 2, 255)                                                \
	X(LOSS_UNANSWERED_AFTER, loss.unanswered_after, 2, 255)

#endif /* ONRP_MAC_CFG_RANGES_H_ */
