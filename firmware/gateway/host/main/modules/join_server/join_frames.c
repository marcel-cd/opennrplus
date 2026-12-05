// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_frames — the join server's frames with the radio
 * (doc/gateway/host-link.org), see join_priv.h.
 *
 *  - In: a pledge's message on the CoJP endpoint (`M`, the gateway's own
 *    pledge, named by the radio's pseudo EUI-64), or relayed by a router
 *    on the relay endpoint (`M` from the router: {pledge EUI-64, message},
 *    <onrp/cvg/relay.h>, plan 4.5d-2); a child lost (`E`).
 *  - Out: the answer as a `P` frame to the gateway's own pledge (a join
 *    link), or as a `D` frame to the router on the relay endpoint, which
 *    hands it to its pledge (rule J1: only over that pledge's join link).
 * One session per pledge either way (the JRC's, by its EUI-64).
 */

#include <string.h>

#include "esp_log.h"

#include <onrp/cvg/ep.h>
#include <onrp/cvg/relay.h>

#include "join_priv.h"
#include "join_server.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_server";

#define HDR          (1U + 8U + 2U) /* 'P' / 'D', EUI-64, CVG endpoint */
#define E_CHILD_LOST 0x02U

/* The join task's: tag, EUI-64, endpoint (little endian), the payload. */
static void send_frame(char tag, const uint8_t eui64[8], uint16_t ep, const uint8_t *msg,
		       size_t len)
{
	static uint8_t buf[HDR + ONRP_RELAY_HDR_LEN + ONRP_COJP_MSG_MAX];
	esp_err_t err;

	if (len > sizeof(buf) - HDR) {
		return;
	}
	buf[0] = (uint8_t)tag;
	memcpy(&buf[1], eui64, 8);
	buf[9] = (uint8_t)(ep & 0xFFU);
	buf[10] = (uint8_t)(ep >> 8);
	memcpy(&buf[HDR], msg, len);
	err = slip_bridge_send(buf, HDR + len);
	if (err != ESP_OK) {
		ESP_LOGW(TAG, "to the radio: %s", esp_err_to_name(err));
	}
}

void join_frames_answer(const item_t *it, const uint8_t *msg, size_t len)
{
	static uint8_t buf[ONRP_RELAY_HDR_LEN + ONRP_COJP_MSG_MAX]; /* the join task's */
	int k;

	if (!it->relayed) {
		send_frame('P', it->eui64, ONRP_CVG_EP_COJP, msg, len);
		return;
	}
	k = onrp_relay_encode(it->eui64, msg, len, buf, sizeof(buf));
	if (k > 0) {
		send_frame('D', it->via, ONRP_CVG_EP_COJP_RELAY, buf, (size_t)k);
	}
}

static void queue(const item_t *it)
{
	if (!join_server_queue(it)) {
		ESP_LOGW(TAG, "busy: a CoJP message dropped (the pledge repeats)");
	}
}

/* Only the SLIP receive task calls them (4 KB of stack): the item is static. */
void join_server_handle_uplink(const uint8_t eui64[8], const uint8_t *payload, size_t len)
{
	static item_t it;

	if (len == 0U || len > sizeof(it.data)) {
		ESP_LOGW(TAG, "CoJP message of %u B dropped", (unsigned int)len);
		return;
	}
	it.kind = JOIN_ITEM_MSG;
	it.relayed = false;
	it.len = (uint16_t)len;
	memcpy(it.eui64, eui64, 8);
	memcpy(it.data, payload, len);
	queue(&it);
}

void join_server_handle_relay(const uint8_t router[8], const uint8_t *payload, size_t len)
{
	static item_t it;
	const uint8_t *msg;
	size_t n;

	if (onrp_relay_decode(payload, len, it.eui64, &msg, &n) != 0 || n > sizeof(it.data)) {
		ESP_LOGW(TAG, "relay message of %u B dropped", (unsigned int)len);
		return;
	}
	it.kind = JOIN_ITEM_MSG;
	it.relayed = true;
	memcpy(it.via, router, 8);
	it.len = (uint16_t)n;
	memcpy(it.data, msg, n);
	queue(&it);
}

/* 'E' from the radio: sub_type, EUI-64, Long RD ID (host-link.org). */
static void on_e_frame(const uint8_t *payload, size_t len, void *user)
{
	static item_t it; /* the SLIP receive task's, like the uplink's */

	(void)user;
	if (len >= 1U + 8U && payload[0] == E_CHILD_LOST) {
		it.kind = JOIN_ITEM_LOST;
		it.len = 0;
		memcpy(it.eui64, &payload[1], 8);
		(void)join_server_queue(&it);
	}
}

esp_err_t join_frames_init(void)
{
	return slip_bridge_register_app_handler('E', on_e_frame, NULL);
}
