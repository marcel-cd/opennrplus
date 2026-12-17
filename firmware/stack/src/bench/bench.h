// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The radio's test tools on a node (CONFIG_ONRP_BENCH_RADIO): the
 * ping-pong tool (`pp`, pingpong.h), the radio's power states and the TX
 * to RX turnaround (`radio`, radio_shell.c, radio_gap.c). They use the
 * radio themselves, without the MAC, while the node is stopped (`mac
 * stop`): one of them at a time. The node on Zephyr calls in here
 * (src/node/zephyr/node_zephyr.c).
 */

#ifndef ONRP_BENCH_H_
#define ONRP_BENCH_H_

#include <stdbool.h>

#include <onrp/phy.h>

#if defined(CONFIG_ONRP_BENCH_RADIO)
/* Before the radio is brought up; once it is up. */
void onrp_bench_init(struct onrp_phy *radio);
void onrp_bench_up(void);
/* Every radio event, in the radio's thread: the tools ignore what is not
 * their own. */
void onrp_bench_radio_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt);
/* The node may start: no tool runs and the radio is on. */
bool onrp_bench_radio_free(void);
#else
static inline void onrp_bench_init(struct onrp_phy *radio)
{
	(void)radio;
}
static inline void onrp_bench_up(void)
{
}
static inline void onrp_bench_radio_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt)
{
	(void)phy;
	(void)evt;
}
static inline bool onrp_bench_radio_free(void)
{
	return true;
}
#endif

/* The node runs (its MAC has the radio). */
bool bench_node_running(void);

#endif /* ONRP_BENCH_H_ */
