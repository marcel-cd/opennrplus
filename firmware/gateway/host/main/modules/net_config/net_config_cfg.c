// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_cfg.c
 * @brief The network's MAC configuration, worked out in one place (rule
 *        C2): the host's starting values (onrp_mac_cfg_defaults(): its
 *        settings file's CONFIG_ONRP_CFG_*) with what the cloud changed
 *        on top (the stored NetworkConfig.mac_config), validated. The
 *        join server works with it and the radio runs it: `!C` carries
 *        every field of it under the cloud's version, so the radio needs
 *        — and has — no values of its own (doc/gateway/host-link.org).
 *
 * The cloud's changes are not valid when they do not decode, hold a value
 * out of its range, do not validate as a whole or make a `!C` larger
 * than a frame carries: the network then runs on the starting values,
 * said once per stored configuration.
 *
 * The airtime entries are for the radio's profiles, which are its code:
 * the host has only the stack's default and passes the cloud's entries on
 * as they came; the radio takes those it has a profile for.
 *
 * Worked out at every use (nothing of it stays in RAM between them); the
 * buffers are static, not on a stack, under one lock.
 */

#include "net_config.h"
#include "net_config_priv.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "pb_decode.h"

#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "net_config";

static SemaphoreHandle_t s_lock;           /* the buffers below */
static net_config_mac_t s_mac;             /* the cloud's changes as stored */
static onrp_cfg_MacConfig s_msg;
static uint8_t s_out[ONRP_MAC_CFG_PB_MAX]; /* a `!C` body */
static bool s_bad_said;                    /* an invalid one: said once */

esp_err_t net_config_cfg_init(void)
{
	if (s_lock == NULL) {
		s_lock = xSemaphoreCreateMutex();
	}
	return s_lock != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

void net_config_cfg_changed(void)
{
	s_bad_said = false;
}

void net_config_cfg_initial(struct onrp_mac_cfg *c)
{
	onrp_mac_cfg_defaults(c);
}

/* The stored changes onto the starting values in c. NULL, or why they
 * are not valid; s_mac holds them after (len 0: none). */
static const char *stored_onto(struct onrp_mac_cfg *c)
{
	const char *why = NULL;

	if (!net_config_mac_get(&s_mac) || s_mac.len == 0) {
		s_mac.len = 0;
		return NULL; /* nothing changed, or no cloud */
	}
	if (onrp_mac_cfg_pb_decode(s_mac.pb, s_mac.len, &s_msg) != 0) {
		return "it does not decode";
	}
	/* Airtime entries for the radio's profiles are skipped here. */
	if (onrp_mac_cfg_from_pb(c, &s_msg) < 0) {
		return "a value out of its range";
	}
	(void)onrp_mac_cfg_validate(c, &why);
	return why;
}

/* The `!C` body of c into s_out: every field (C2), then the cloud's
 * airtime entries (MacConfig.airtime) out of s_mac, octet for octet.
 * Its length, or -1 if it does not fit. */
static int body_of(const struct onrp_mac_cfg *c)
{
	pb_istream_t s = pb_istream_from_buffer(s_mac.pb, s_mac.len);
	pb_wire_type_t wt;
	uint32_t tag;
	bool eof;
	int n;

	onrp_mac_cfg_to_pb(c, &s_msg);
	s_msg.airtime_count = 0; /* the host's profiles: not the radio's */
	n = onrp_mac_cfg_pb_encode(&s_msg, s_out, sizeof(s_out));
	while (n >= 0 && s.bytes_left > 0) {
		size_t at = s_mac.len - s.bytes_left, len;

		if (!pb_decode_tag(&s, &wt, &tag, &eof) || !pb_skip_field(&s, wt)) {
			break;
		}
		len = (s_mac.len - s.bytes_left) - at;
		if (tag != onrp_cfg_MacConfig_airtime_tag) {
			continue;
		}
		if ((size_t)n + len > sizeof(s_out)) {
			return -1;
		}
		memcpy(&s_out[n], &s_mac.pb[at], len);
		n += (int)len;
	}
	return n;
}

/* With the lock held: the network's configuration into c, its `!C` body
 * into s_out; the body's length (negative: none could be made). */
static int effective(struct onrp_mac_cfg *c)
{
	const char *why;
	int n;

	onrp_mac_cfg_defaults(c);
	why = stored_onto(c);
	n = why == NULL ? body_of(c) : -1;
	if (n >= 0) {
		return n;
	}
	if (!s_bad_said) {
		s_bad_said = true;
		ESP_LOGW(TAG, "the cloud's MAC configuration v%u is not valid: %s — the network "
			      "runs on the starting values", (unsigned)s_mac.version,
			 why != NULL ? why : "larger than a `!C` carries");
	}
	onrp_mac_cfg_defaults(c);
	s_mac.len = 0;
	return body_of(c);
}

static void wipe(void)
{
	memset(&s_mac, 0, sizeof(s_mac));
	memset(&s_msg, 0, sizeof(s_msg));
	memset(s_out, 0, sizeof(s_out));
}

void net_config_cfg(struct onrp_mac_cfg *c)
{
	if (s_lock == NULL) {
		onrp_mac_cfg_defaults(c); /* before init: no cloud's yet */
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	(void)effective(c);
	wipe();
	xSemaphoreGive(s_lock);
}

void net_config_cfg_push(void)
{
	struct onrp_mac_cfg c;
	int n;

	if (s_lock == NULL) {
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	n = effective(&c);
	if (n < 0) {
		ESP_LOGE(TAG, "no MAC configuration for the radio could be made — none sent");
	} else {
		ESP_LOGI(TAG, "MAC configuration to the radio: v%u, every field, %d octets",
			 (unsigned)c.version, n);
		(void)slip_bridge_send_mac_config(s_out, (size_t)n);
	}
	wipe();
	xSemaphoreGive(s_lock);
}
