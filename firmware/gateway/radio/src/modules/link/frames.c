// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * frames.c — application frames of the host link
 * (doc/gateway/host-link.org): `M` uplinks and `E` child events to the
 * host; `D` downlinks and `P` (to a pledge over its join link)
 * from it to the handler the MAC side registers; the `X` echo test.
 * `D` / `P`: eui64[8] + CVG endpoint (2, LE) + payload. Link version 14:
 * `M` carries the message's hops (1) and delay (4, ms; all ones: not
 * known) after the endpoint; `Q` is a `D` behind a reference (2), and
 * `R` (reference, 1 delivered / 0 not) says what became of it.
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

#define APP_HDR (1U + LINK_EUI64_LEN + 2U) /* tag, EUI-64, endpoint */
#define UP_HDR  (APP_HDR + 1U + 4U)        /* ... hops, delay */
#define REF_LEN 2U
BUILD_ASSERT(UP_HDR + CONFIG_ONRP_NET_SDU_MAX <= FRAME_MAX,
	     "the largest message (CONFIG_ONRP_NET_SDU_MAX) must fit a link frame "
	     "(LINK_FRAME_MAX)");

static atomic_t echo_replies;
static link_down_cb_t down_cb;

/* ---- Radio → host: `M`, `E` ------------------------------------------------------ */

int link_uplink(const uint8_t eui64[LINK_EUI64_LEN], uint16_t ep, uint8_t hops,
		uint32_t delay_ms, const uint8_t *payload, size_t len)
{
	uint8_t hdr[UP_HDR];

	if (len + UP_HDR > FRAME_MAX) {
		return -EMSGSIZE;
	}
	hdr[0] = TAG_MESH_UP;
	memcpy(&hdr[1], eui64, LINK_EUI64_LEN);
	sys_put_le16(ep, &hdr[1 + LINK_EUI64_LEN]);
	hdr[APP_HDR] = hops;
	sys_put_le32(delay_ms, &hdr[APP_HDR + 1U]);
	return link_send2(hdr, sizeof(hdr), payload, len);
}

int link_down_result(uint16_t ref, bool delivered)
{
	uint8_t out[1 + REF_LEN + 1];

	out[0] = TAG_RESULT;
	sys_put_le16(ref, &out[1]);
	out[1 + REF_LEN] = delivered ? 1U : 0U;
	return link_send(out, sizeof(out));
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

void link_down_handler_set(link_down_cb_t cb)
{
	down_cb = cb;
}

void link_frames_on_down(const uint8_t *f, size_t len)
{
	if (len < APP_HDR || down_cb == NULL) {
		link_counters.dropped_d++;
		LOG_WRN("D frame (%u B) dropped: %s", (unsigned)len,
			len < APP_HDR ? "too short" : "no MAC");
		return;
	}
	down_cb(&f[1], sys_get_le16(&f[1 + LINK_EUI64_LEN]), &f[APP_HDR], len - APP_HDR, 0U, false);
}

/* `Q`: tag, reference (2), then a `D` frame's content. */
void link_frames_on_down_ref(const uint8_t *f, size_t len)
{
	const uint8_t *d = &f[REF_LEN]; /* as a `D` frame from its tag on */
	uint16_t ref;

	if (len < APP_HDR + REF_LEN || down_cb == NULL) {
		link_counters.dropped_d++;
		LOG_WRN("Q frame (%u B) dropped: %s", (unsigned)len,
			len < APP_HDR + REF_LEN ? "too short" : "no MAC");
		if (len >= 1U + REF_LEN) {
			(void)link_down_result(sys_get_le16(&f[1]), false);
		}
		return;
	}
	ref = sys_get_le16(&f[1]);
	down_cb(&d[1], sys_get_le16(&d[1 + LINK_EUI64_LEN]), &d[APP_HDR], len - REF_LEN - APP_HDR,
		ref, false);
}

void link_frames_on_pledge(const uint8_t *f, size_t len)
{
	if (len < APP_HDR || down_cb == NULL) {
		link_counters.dropped_p++;
		LOG_WRN("P frame (%u B) dropped: %s", (unsigned)len,
			len < APP_HDR ? "too short" : "no MAC");
		return;
	}
	down_cb(&f[1], sys_get_le16(&f[1 + LINK_EUI64_LEN]), &f[APP_HDR], len - APP_HDR, 0U, true);
}

/* ---- `X` echo test -------------------------------------------------------------------- */

void link_frames_on_test(const uint8_t *frame, size_t len)
{
	/* frame[0] = 'X', frame[1] = sub-type, rest = opaque payload. */
	if (len < 2) {
		return;
	}
	if (frame[1] == TEST_ECHO_REQ) {
		const uint8_t hdr[2] = {frame[0], TEST_ECHO_REP};

		(void)link_send2(hdr, sizeof(hdr), &frame[2], len - 2U);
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
