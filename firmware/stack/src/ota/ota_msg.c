// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update's messages (TS 103 874-4 V2.1.1 clause 6, Tables 6.2-1 to
 * 6.8-1; <onrp/ota_msg.h>). Every message: Message ID (1), Version (1),
 * OTA Process ID (1); then
 *   Start Transfer, Block Transfer Failure, Block Request, the two block
 *   transfers: OTA Software Image ID (2)
 *   First Block Transfer: Length (4), the data block (offset 0)
 *   Block Transfer Failure: Error cause (1)
 *   Block Request: Offset (4)
 *   Block Transfer: Offset (4), the data block
 * A data block runs to the end of the PDU (6.4, 6.7). Big-endian (4.4).
 */

#include <errno.h>
#include <string.h>

#include <onrp/ota_msg.h>

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

static uint16_t get16(const uint8_t *p)
{
	return (uint16_t)(p[0] << 8 | p[1]);
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* The fixed part of each message, data blocks not counted. */
static int fixed_len(uint8_t id)
{
	switch (id) {
	case ONRP_OTA_MSG_AVAILABLE:
	case ONRP_OTA_MSG_COMPLETED:
		return 3;
	case ONRP_OTA_MSG_START:
		return 5;
	case ONRP_OTA_MSG_FAILURE:
		return 6;
	case ONRP_OTA_MSG_FIRST:
	case ONRP_OTA_MSG_REQUEST:
	case ONRP_OTA_MSG_BLOCK:
		return 9;
	default:
		return -EBADMSG;
	}
}

static bool has_data(uint8_t id)
{
	return id == ONRP_OTA_MSG_FIRST || id == ONRP_OTA_MSG_BLOCK;
}

int onrp_ota_msg_encode(const struct onrp_ota_msg *m, uint8_t *buf, size_t cap)
{
	int k = fixed_len(m->id);
	size_t n = has_data(m->id) ? m->data_len : 0U;

	if (k < 0 || (n != 0 && m->data == NULL) || (m->id == ONRP_OTA_MSG_FAILURE &&
						     m->cause > ONRP_OTA_CAUSE_GENERAL)) {
		return -EINVAL;
	}
	if (cap < (size_t)k + n) {
		return -ENOBUFS;
	}
	buf[0] = m->id;
	buf[1] = m->version;
	buf[2] = m->process;
	if (k > 3) {
		put16(&buf[3], m->image);
	}
	switch (m->id) {
	case ONRP_OTA_MSG_FIRST:
		put32(&buf[5], m->length);
		break;
	case ONRP_OTA_MSG_FAILURE:
		buf[5] = m->cause;
		break;
	case ONRP_OTA_MSG_REQUEST:
	case ONRP_OTA_MSG_BLOCK:
		put32(&buf[5], m->offset);
		break;
	default:
		break;
	}
	if (n != 0) {
		memcpy(&buf[k], m->data, n);
	}
	return k + (int)n;
}

int onrp_ota_msg_decode(const uint8_t *buf, size_t len, struct onrp_ota_msg *m)
{
	int k;

	memset(m, 0, sizeof(*m));
	if (len < 1U) {
		return -EMSGSIZE;
	}
	k = fixed_len(buf[0]);
	if (k < 0) {
		return k;
	}
	if (len < (size_t)k) {
		return -EMSGSIZE;
	}
	m->id = buf[0];
	m->version = buf[1];
	m->process = buf[2];
	if (k > 3) {
		m->image = get16(&buf[3]);
	}
	switch (m->id) {
	case ONRP_OTA_MSG_FIRST:
		m->length = get32(&buf[5]);
		break;
	case ONRP_OTA_MSG_FAILURE:
		m->cause = buf[5];
		if (m->cause > ONRP_OTA_CAUSE_GENERAL) {
			return -EBADMSG; /* Table 6.5-2: reserved */
		}
		break;
	case ONRP_OTA_MSG_REQUEST:
	case ONRP_OTA_MSG_BLOCK:
		m->offset = get32(&buf[5]);
		break;
	default:
		break;
	}
	if (has_data(m->id)) {
		m->data = &buf[k];
		m->data_len = len - (size_t)k;
	}
	return 0;
}
