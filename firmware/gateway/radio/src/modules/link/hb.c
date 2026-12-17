// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * hb.c — `!H`, the radio's heartbeat to the host (doc/gateway/
 * host-link.org): every LINK_HEARTBEAT_MS its uptime, the link's
 * counters, the MAC's children and its PHY / MAC state (from tybus). The
 * host resets the radio after 3 missed ones.
 *
 *   '!' 'H' uptime_s(4) rx_frames(4) tx_frames(4) crc_errors(2)
 *           children(2) state(1)
 */

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include "events.h"
#include "link_priv.h"

enum hb_state {
	HB_PHY_DOWN = 0,
	HB_PHY_UP = 1,
	HB_MAC_RUNNING = 2,
};

static struct k_work_delayable hb_work;
static atomic_t hb_state = ATOMIC_INIT(HB_PHY_DOWN);
static atomic_t hb_children; /* the MAC's children (gw_mac.c) */

void link_children_set(uint16_t n)
{
	atomic_set(&hb_children, n);
}

static void hb_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	uint8_t out[2 + 4 + 4 + 4 + 2 + 2 + 1];
	uint32_t uptime_s = (uint32_t)(k_uptime_get() / 1000);

	out[0] = TAG_CTRL_REPLY;
	out[1] = 'H';
	sys_put_le32(uptime_s, &out[2]);
	sys_put_le32(link_counters.rx_frames, &out[6]);
	sys_put_le32(link_counters.tx_frames, &out[10]);
	sys_put_le16((uint16_t)MIN(link_counters.crc_errors, UINT16_MAX), &out[14]);
	sys_put_le16((uint16_t)atomic_get(&hb_children), &out[16]);
	out[18] = (uint8_t)atomic_get(&hb_state);
	(void)link_send(out, sizeof(out));

	k_work_schedule_for_queue(&link_wq, &hb_work, K_MSEC(LINK_HEARTBEAT_MS));
}

void link_hb_start(void)
{
	k_work_schedule_for_queue(&link_wq, &hb_work, K_MSEC(LINK_HEARTBEAT_MS));
}

/* ---- tybus: the state the heartbeat carries ------------------------------------------ */

static void on_phy_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_PHY_UP);
}

static void on_phy_failed(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_PHY_DOWN);
}

static void on_mac_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_MAC_RUNNING);
}

static void on_mac_down(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&hb_state, HB_PHY_UP);
}

static const TyBusStateTableRow link_table[] = {
	{NULL, APP_EVENT_PHY_UP, NULL, on_phy_up, NULL, NULL, false},
	{NULL, APP_EVENT_PHY_FAILED, NULL, on_phy_failed, NULL, NULL, false},
	{NULL, APP_EVENT_MAC_UP, NULL, on_mac_up, NULL, NULL, false},
	{NULL, APP_EVENT_MAC_DOWN, NULL, on_mac_down, NULL, NULL, false},
};

static TyBusSubscriber link_sub =
	TB_SUBSCRIBER("link", link_table, TB_ROW_COUNT(link_table), NULL);

void link_hb_init(void)
{
	k_work_init_delayable(&hb_work, hb_handler);
	tyBusSubscribe(&link_sub);
}
