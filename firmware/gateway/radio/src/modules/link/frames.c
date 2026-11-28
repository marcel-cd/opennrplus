// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * frames.c — application frames of the host link
 * (doc/gateway/host-link.md): `M` uplinks and `E` child events to the
 * host, `D` / `P` downlinks from it (dropped until the MAC exists), and
 * the `X` echo test.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/byteorder.h>

#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define TEST_ECHO_REQ 0x01U
#define TEST_ECHO_REP 0x02U

static atomic_t echo_replies;

/* ---- Radio → host: `M`, `E` ------------------------------------------------------ */

int link_uplink(const uint8_t eui64[LINK_EUI64_LEN], const uint8_t *frame,
		size_t len)
{
	uint8_t out[FRAME_MAX];

	if (len + 1 + LINK_EUI64_LEN > sizeof(out)) {
		return -EMSGSIZE;
	}
	out[0] = TAG_MESH_UP;
	memcpy(&out[1], eui64, LINK_EUI64_LEN);
	memcpy(&out[1 + LINK_EUI64_LEN], frame, len);
	return link_send(out, 1 + LINK_EUI64_LEN + len);
}

int link_child_event(enum link_child_event ev,
		     const uint8_t eui64[LINK_EUI64_LEN], uint32_t long_rd_id)
{
	uint8_t out[1 + 1 + LINK_EUI64_LEN + 4];

	out[0] = TAG_EVENT;
	out[1] = (uint8_t)ev;
	memcpy(&out[2], eui64, LINK_EUI64_LEN);
	sys_put_le32(long_rd_id, &out[2 + LINK_EUI64_LEN]);
	return link_send(out, sizeof(out));
}

/* ---- Host → radio: `D`, `P` (link work queue) --------------------------------------- */

void link_frames_on_down(const uint8_t *f, size_t len)
{
	ARG_UNUSED(f);
	/* No MAC yet (plan task 4.2). */
	link_counters.dropped_d++;
	LOG_DBG("D frame (%u B) dropped: no MAC", (unsigned)len);
}

void link_frames_on_pledge(const uint8_t *f, size_t len)
{
	ARG_UNUSED(f);
	link_counters.dropped_p++;
	LOG_DBG("P frame (%u B) dropped: no MAC", (unsigned)len);
}

/* ---- `X` echo test -------------------------------------------------------------------- */

void link_frames_on_test(const uint8_t *frame, size_t len)
{
	/* frame[0] = 'X', frame[1] = sub-type, rest = opaque payload. */
	if (len < 2) {
		return;
	}
	if (frame[1] == TEST_ECHO_REQ) {
		uint8_t out[FRAME_MAX];

		memcpy(out, frame, len);
		out[1] = TEST_ECHO_REP;
		(void)link_send(out, len);
	} else if (frame[1] == TEST_ECHO_REP) {
		atomic_inc(&echo_replies);
		link_counters.echo_rx++;
	}
}

int link_echo_test(uint32_t n, uint16_t len, uint32_t *replies,
		   uint32_t *elapsed_ms)
{
	static uint8_t req[FRAME_MAX];

	len = CLAMP(len, 6U, FRAME_MAX);
	atomic_set(&echo_replies, 0);

	int64_t start = k_uptime_get();

	for (uint32_t i = 0; i < n; i++) {
		req[0] = TAG_TEST;
		req[1] = TEST_ECHO_REQ;
		sys_put_le32(i, &req[2]);
		for (uint16_t j = 6; j < len; j++) {
			req[j] = (uint8_t)(i + j); /* includes 0xC0 / 0xDB now and then */
		}
		if (link_send(req, len) != 0) {
			break;
		}
	}
	/* Replies arrive on the link work queue. */
	int64_t deadline = k_uptime_get() + 1000;

	while ((uint32_t)atomic_get(&echo_replies) < n && k_uptime_get() < deadline) {
		k_sleep(K_MSEC(5));
	}
	*replies = (uint32_t)atomic_get(&echo_replies);
	*elapsed_ms = (uint32_t)(k_uptime_get() - start);
	return 0;
}
