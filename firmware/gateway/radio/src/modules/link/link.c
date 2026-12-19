// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * link.c — radio side of the host link. Spec: doc/gateway/host-link.org.
 * This file: init, the link work queue, frame dispatch, the counters.
 * The pieces are listed in link_priv.h.
 *
 * RX: the UART callback (uart.c) copies each DMA chunk into a ring and
 * kicks the link work queue, which runs the SLIP decoder (slip.c),
 * checks the CRC and dispatches the frame here. TX: link_send() (uart.c)
 * appends the CRC, SLIP-encodes and starts one DMA transfer.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "link_priv.h"

LOG_MODULE_REGISTER(link, CONFIG_LINK_LOG_LEVEL);

/* The link's work runs the update's host reads to their end: the update
 * entity's pump, its blocks as messages, the MAC's PDU build.
 * 2 KB overflowed there (the bench, 2026-12-09); 4 KB as the shell's. */
K_THREAD_STACK_DEFINE(link_wq_stack, 4096);
struct k_work_q link_wq;

struct link_stats link_counters;

void link_dispatch(const uint8_t *f, size_t len)
{
	link_counters.rx_frames++;

	switch (f[0]) {
	case TAG_CTRL_QUERY:
		link_ctrl_on_query(f, len);
		break;
	case TAG_CTRL_REPLY:
		link_ctrl_on_reply(f, len);
		break;
	case TAG_FLEET:
		link_fleet_on_frame(&f[1], len - 1);
		break;
	case TAG_DOWN:
		link_frames_on_down(f, len);
		break;
	case TAG_PLEDGE:
		link_frames_on_pledge(f, len);
		break;
	case TAG_DOWN_REF:
		link_frames_on_down_ref(f, len);
		break;
	case TAG_TEST:
		link_frames_on_test(f, len);
		break;
	case TAG_UPDATE:
		link_update_on_frame(&f[1], len - 1);
		break;
	case TAG_PEER_DOWN:
	case TAG_PEER_WORD:
	case TAG_GATEWAYS:
		link_peer_on_frame(f, len);
		break;
	default:
		link_counters.unknown++;
		break;
	}
}

void link_stats_get(struct link_stats *out)
{
	*out = link_counters;
}

int link_init(void)
{
	if (!link_uart_ready()) {
		LOG_ERR("host UART not ready");
		return -ENODEV;
	}

	k_work_queue_start(&link_wq, link_wq_stack, K_THREAD_STACK_SIZEOF(link_wq_stack),
			   K_PRIO_PREEMPT(5), &(struct k_work_queue_config){.name = "link"});
	link_uart_work_init();
	link_hb_init(); /* heartbeat work, tybus */

	int err = link_uart_start();

	if (err) {
		LOG_ERR("UART async setup failed (%d)", err);
		return err;
	}

	/* Tell a host that is already running that we (re)started. One `?F`
	 * covers both the network config and the fleet table; F SYNC_REQUEST
	 * is only for a fleet table that overflowed. */
	const uint8_t query_cfg[] = {TAG_CTRL_QUERY, 'F'};

	(void)link_send(query_cfg, sizeof(query_cfg));

	link_hb_start();

	LOG_INF("host link on %s, link version %u", link_uart_name(), LINK_VERSION);
	return 0;
}
