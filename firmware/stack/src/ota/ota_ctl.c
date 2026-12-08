// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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
 * MSB (4.4), so the delay unit is the top two bits and extension bit 0
 * is 0x80. Reserved extension bits are ignored (A.1: "unsupported
 * content is ignored").
 */

#include <errno.h>

#include <onrp/ota_msg.h>

int onrp_ota_ctl_encode(const struct onrp_ota_ctl *c, uint8_t *buf, size_t cap)
{
	size_t n = c->has_ep ? ONRP_OTA_CTL_MAX : ONRP_OTA_CTL_LEN;

	if (c->action > ONRP_OTA_ACTION_USE_DELAY || c->delay_unit > ONRP_OTA_UNIT_DAYS ||
	    c->delay > 0x3FU) {
		return -EINVAL;
	}
	if (cap < n) {
		return -ENOBUFS;
	}
	buf[0] = c->process;
	buf[1] = (uint8_t)(c->image >> 8);
	buf[2] = (uint8_t)c->image;
	buf[3] = (uint8_t)(c->length >> 24);
	buf[4] = (uint8_t)(c->length >> 16);
	buf[5] = (uint8_t)(c->length >> 8);
	buf[6] = (uint8_t)c->length;
	buf[7] = c->action;
	buf[8] = (uint8_t)(c->delay_unit << 6 | c->delay);
	buf[9] = c->has_ep ? ONRP_OTA_EXT_EP : 0U;
	if (c->has_ep) {
		buf[10] = (uint8_t)(c->ep >> 8);
		buf[11] = (uint8_t)c->ep;
	}
	return (int)n;
}

int onrp_ota_ctl_decode(const uint8_t *buf, size_t len, struct onrp_ota_ctl *c, size_t *used)
{
	if (len < ONRP_OTA_CTL_LEN) {
		return -EMSGSIZE;
	}
	*c = (struct onrp_ota_ctl){
		.process = buf[0],
		.image = (uint16_t)(buf[1] << 8 | buf[2]),
		.length = (uint32_t)buf[3] << 24 | (uint32_t)buf[4] << 16 | (uint32_t)buf[5] << 8 |
			  buf[6],
		.action = buf[7],
		.delay_unit = (uint8_t)(buf[8] >> 6),
		.delay = (uint8_t)(buf[8] & 0x3FU),
		.has_ep = (buf[9] & ONRP_OTA_EXT_EP) != 0,
	};
	*used = ONRP_OTA_CTL_LEN;
	if (c->has_ep) {
		if (len < ONRP_OTA_CTL_MAX) {
			return -EMSGSIZE;
		}
		c->ep = (uint16_t)(buf[10] << 8 | buf[11]);
		*used = ONRP_OTA_CTL_MAX;
	}
	if (c->action > ONRP_OTA_ACTION_USE_DELAY) {
		return -EBADMSG; /* Table A.2-1 codes 0..3 only */
	}
	return 0;
}

uint32_t onrp_ota_ctl_delay_s(const struct onrp_ota_ctl *c)
{
	static const uint32_t unit_s[] = {0U, 60U, 3600U, 86400U}; /* 00 reserved */

	return unit_s[c->delay_unit & 3U] * c->delay;
}
