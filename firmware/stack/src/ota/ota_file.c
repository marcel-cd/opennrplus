// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The OTA file (TS 103 874-4 V2.1.1 4.2, Tables 4.2-1, 4.2-2) — its
 * header and the OTA Software Image ID, a CRC-16 of the software image
 * file (TS 103 636-3 6.1.2) — and the header in clear at the start of
 * OpenNR+'s software image file (impl., doc/node/update.org). Big-endian
 * (4.4). <onrp/ota_msg.h>.
 */

#include <errno.h>
#include <string.h>

#include <onrp/ota_msg.h>

uint16_t onrp_ota_crc16(uint16_t crc, const uint8_t *data, size_t len)
{
	/* MSB first: bit 0 of an octet is sent first (4.4). */
	for (size_t i = 0; i < len; i++) {
		crc ^= (uint16_t)(data[i] << 8);
		for (int b = 0; b < 8; b++) {
			crc = (crc & 0x8000U) != 0 ? (uint16_t)(crc << 1 ^ 0x1021U) : (uint16_t)(crc << 1);
		}
	}
	return crc;
}

static int vendor_len(uint8_t type)
{
	switch (type) {
	case ONRP_OTA_VENDOR_EP:
		return 2;
	case ONRP_OTA_VENDOR_UUID:
		return 16;
	case ONRP_OTA_VENDOR_EUI64:
		return 8;
	default:
		return -EBADMSG; /* Table 4.2-2: reserved */
	}
}

int onrp_ota_file_hdr_len(const uint8_t *buf, size_t len)
{
	int v;

	if (len < ONRP_OTA_FILE_HDR_MIN) {
		return -EMSGSIZE;
	}
	v = vendor_len(buf[7]);
	return v < 0 ? v : (int)ONRP_OTA_FILE_HDR_MIN + v;
}

int onrp_ota_file_hdr_encode(const struct onrp_ota_file_hdr *h, uint8_t *buf, size_t cap)
{
	int v = vendor_len(h->vendor_type);

	if (v < 0) {
		return -EINVAL;
	}
	if (cap < ONRP_OTA_FILE_HDR_MIN + (size_t)v) {
		return -ENOBUFS;
	}
	buf[0] = h->version;
	buf[1] = (uint8_t)(h->length >> 24);
	buf[2] = (uint8_t)(h->length >> 16);
	buf[3] = (uint8_t)(h->length >> 8);
	buf[4] = (uint8_t)h->length;
	buf[5] = (uint8_t)(h->image >> 8);
	buf[6] = (uint8_t)h->image;
	buf[7] = h->vendor_type;
	memcpy(&buf[ONRP_OTA_FILE_HDR_MIN], h->vendor, (size_t)v);
	return (int)ONRP_OTA_FILE_HDR_MIN + v;
}

int onrp_ota_file_hdr_decode(const uint8_t *buf, size_t len, struct onrp_ota_file_hdr *h)
{
	int n = onrp_ota_file_hdr_len(buf, len);

	if (n < 0) {
		return n;
	}
	if (len < (size_t)n) {
		return -EMSGSIZE;
	}
	memset(h, 0, sizeof(*h));
	h->version = buf[0];
	h->length = (uint32_t)buf[1] << 24 | (uint32_t)buf[2] << 16 | (uint32_t)buf[3] << 8 | buf[4];
	h->image = (uint16_t)(buf[5] << 8 | buf[6]);
	h->vendor_type = buf[7];
	h->vendor_len = (uint8_t)(n - (int)ONRP_OTA_FILE_HDR_MIN);
	memcpy(h->vendor, &buf[ONRP_OTA_FILE_HDR_MIN], h->vendor_len);
	return n;
}

int onrp_ota_clear_hdr_encode(const struct onrp_ota_clear_hdr *h, uint8_t *buf, size_t cap)
{
	if (cap < ONRP_OTA_CLEAR_LEN) {
		return -ENOBUFS;
	}
	buf[0] = h->format;
	buf[1] = h->hw_model;
	buf[2] = h->major;
	buf[3] = h->minor;
	buf[4] = (uint8_t)(h->revision >> 8);
	buf[5] = (uint8_t)h->revision;
	for (int i = 0; i < 4; i++) {
		buf[6 + i] = (uint8_t)(h->build >> (24 - 8 * i));
		buf[10 + i] = (uint8_t)(h->image_len >> (24 - 8 * i));
	}
	memcpy(&buf[14], h->hash, sizeof(h->hash));
	memcpy(&buf[46], h->nonce, sizeof(h->nonce));
	return (int)ONRP_OTA_CLEAR_LEN;
}

int onrp_ota_clear_hdr_decode(const uint8_t *buf, size_t len, struct onrp_ota_clear_hdr *h)
{
	if (len < ONRP_OTA_CLEAR_LEN) {
		return -EMSGSIZE;
	}
	memset(h, 0, sizeof(*h));
	h->format = buf[0];
	h->hw_model = buf[1];
	h->major = buf[2];
	h->minor = buf[3];
	h->revision = (uint16_t)(buf[4] << 8 | buf[5]);
	for (int i = 0; i < 4; i++) {
		h->build = h->build << 8 | buf[6 + i];
		h->image_len = h->image_len << 8 | buf[10 + i];
	}
	memcpy(h->hash, &buf[14], sizeof(h->hash));
	memcpy(h->nonce, &buf[46], sizeof(h->nonce));
	return h->format == ONRP_OTA_CLEAR_FORMAT ? (int)ONRP_OTA_CLEAR_LEN : -EBADMSG;
}
