// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The OTA Control Element (TS 103 874-4 V2.1.1 Annex A.2, Tables A.2-1,
 * A.2-2; <onrp/ota_msg.h>): the CDD data item of endpoint 0x8007.
 *
 *   OTA Process ID (8) | OTA Software Image ID (16) | Length (32) |
 *   Action (8) | Delay unit (2) | Process delay (6) | OTA Extensions (8)
 *   [ | EndPoint (16) when extension bit 0 is set ]
 *
 * 10 octets plus the extensions, big-endian; bit 0 of an octet is its
 * MSB (4.4), so extension bit 0 is 0x80. Reserved extension bits are
 * ignored (A.1: "unsupported content is ignored").
 *
 * Not supported (rule O1): action 3, "processing allowed after process
 * delay", and with it the delay. Nothing here tells a node when to take
 * an image into use: the delay's octet is sent as 0 and not read, and a
 * received action 3 is action 1 — the file is passed on, not taken into
 * use (A.1 allows content that is not supported to be ignored).
 */

#include <errno.h>

#include <onrp/ota_msg.h>

#define OTA_ACTION_AFTER_DELAY 3U /* Table A.2-1; not supported */

int onrp_ota_ctl_encode(const struct onrp_ota_ctl *c, uint8_t *buf, size_t cap)
{
	size_t n = c->has_endpoint ? ONRP_OTA_CTL_MAX : ONRP_OTA_CTL_LEN;

	if (c->action > ONRP_OTA_ACTION_USE) {
		return -EINVAL;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	buf[0] = c->process_id;
	buf[1] = (uint8_t)(c->image_id >> 8);
	buf[2] = (uint8_t)c->image_id;
	buf[3] = (uint8_t)(c->image_len >> 24);
	buf[4] = (uint8_t)(c->image_len >> 16);
	buf[5] = (uint8_t)(c->image_len >> 8);
	buf[6] = (uint8_t)c->image_len;
	buf[7] = c->action;
	buf[8] = 0U; /* delay unit, process delay: not used */
	buf[9] = c->has_endpoint ? ONRP_OTA_EXT_EP : 0U;
	if (c->has_endpoint) {
		buf[10] = (uint8_t)(c->endpoint >> 8);
		buf[11] = (uint8_t)c->endpoint;
	}
	return (int)n;
}

int onrp_ota_ctl_decode(const uint8_t *buf, size_t len, struct onrp_ota_ctl *c, size_t *used)
{
	if (len < ONRP_OTA_CTL_LEN) {
		return -EMSGSIZE;
	}
	*c = (struct onrp_ota_ctl){
		.process_id = buf[0],
		.image_id = (uint16_t)(buf[1] << 8 | buf[2]),
		.image_len = (uint32_t)buf[3] << 24 | (uint32_t)buf[4] << 16 | (uint32_t)buf[5] << 8 |
			  buf[6],
		.action = buf[7],
		.has_endpoint = (buf[9] & ONRP_OTA_EXT_EP) != 0,
	};
	*used = ONRP_OTA_CTL_LEN;
	if (c->has_endpoint) {
		if (len < ONRP_OTA_CTL_MAX) {
			return -EMSGSIZE;
		}
		c->endpoint = (uint16_t)(buf[10] << 8 | buf[11]);
		*used = ONRP_OTA_CTL_MAX;
	}
	if (c->action > OTA_ACTION_AFTER_DELAY) {
		return -EBADMSG; /* Table A.2-1 codes 0..3 only */
	}
	if (c->action == OTA_ACTION_AFTER_DELAY) {
		c->action = ONRP_OTA_ACTION_DISTRIBUTE;
	}
	return 0;
}
