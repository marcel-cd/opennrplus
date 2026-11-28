// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   tinyframe.c
 * @brief  Minimal TinyFrame-style byte-stream framer with CRC-16.
 */
#include "tinyframe.h"

#include <stdatomic.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* CRC-16/CCITT-FALSE — poly 0x1021, init 0xFFFF, no reflect, no xor.   */
/* ------------------------------------------------------------------ */

uint16_t tf_crc16_update(uint16_t crc, uint8_t b)
{
	crc ^= (uint16_t)b << 8;
	for (int i = 0; i < 8; i++) {
		crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021)
		                     : (uint16_t)(crc << 1);
	}
	return crc;
}

uint16_t tf_crc16(const uint8_t *data, size_t len)
{
	uint16_t crc = 0xFFFFu;
	for (size_t i = 0; i < len; i++) {
		crc = tf_crc16_update(crc, data[i]);
	}
	return crc;
}

/* ------------------------------------------------------------------ */
/* Encode                                                               */
/* ------------------------------------------------------------------ */

int tf_encode(uint8_t type, uint16_t id,
              const uint8_t *payload, size_t payload_len,
              uint8_t *out, size_t out_size)
{
	if (!out || type == 0) {
		return -1;
	}
	if (payload_len > TF_MAX_PAYLOAD) {
		return -3;
	}
	if (payload_len > 0 && payload == NULL) {
		return -1;
	}
	const size_t total = payload_len + TF_OVERHEAD;
	if (out_size < total) {
		return -2;
	}

	out[0] = TF_SOF;
	out[1] = (uint8_t)(payload_len >> 8);
	out[2] = (uint8_t) payload_len;
	out[3] = type;
	out[4] = (uint8_t)(id >> 8);
	out[5] = (uint8_t) id;
	if (payload_len > 0) {
		memcpy(&out[TF_HDR_SIZE], payload, payload_len);
	}

	/* CRC over LEN..PAYLOAD (everything except SOF and CRC). */
	uint16_t crc = 0xFFFFu;
	for (size_t i = 1; i < TF_HDR_SIZE + payload_len; i++) {
		crc = tf_crc16_update(crc, out[i]);
	}
	out[TF_HDR_SIZE + payload_len + 0] = (uint8_t)(crc >> 8);
	out[TF_HDR_SIZE + payload_len + 1] = (uint8_t) crc;
	return (int)total;
}

/* Monotonic 16-bit frame ID. atomic_uint isn't guaranteed exactly
 * 16-bit width, so we use uint32_t and mask on read. */
static atomic_uint s_next_id;

uint16_t tf_next_id(void)
{
	unsigned next = atomic_fetch_add(&s_next_id, 1u);
	return (uint16_t)(next & 0xFFFFu);
}

/* ------------------------------------------------------------------ */
/* Decode                                                               */
/* ------------------------------------------------------------------ */

void tf_decoder_reset(tf_decoder_t *dec)
{
	if (!dec) return;
	dec->state = TF_RX_SOF;
	dec->expected_len = 0;
	dec->bytes_in_payload = 0;
	dec->type = 0;
	dec->id = 0;
	dec->calc_crc = 0xFFFFu;
	dec->rx_crc = 0;
}

void tf_decoder_init(tf_decoder_t *dec,
                     uint8_t *buf, size_t buf_size,
                     tf_frame_cb_t cb, void *user)
{
	if (!dec) return;
	dec->buf = buf;
	dec->buf_size = buf_size;
	dec->cb = cb;
	dec->user = user;
	tf_decoder_reset(dec);
}

static void emit(tf_decoder_t *dec)
{
	if (dec->cb) {
		dec->cb(dec->type, dec->id,
		        dec->buf, dec->expected_len, dec->user);
	}
}

void tf_decoder_feed(tf_decoder_t *dec, const uint8_t *data, size_t len)
{
	if (!dec || !data) return;

	for (size_t i = 0; i < len; i++) {
		uint8_t b = data[i];
		switch (dec->state) {

		case TF_RX_SOF:
			if (b == TF_SOF) {
				dec->calc_crc = 0xFFFFu;
				dec->bytes_in_payload = 0;
				dec->state = TF_RX_LEN_HI;
			}
			break;

		case TF_RX_LEN_HI:
			dec->expected_len = (uint16_t)b << 8;
			dec->calc_crc = tf_crc16_update(dec->calc_crc, b);
			dec->state = TF_RX_LEN_LO;
			break;

		case TF_RX_LEN_LO:
			dec->expected_len |= b;
			dec->calc_crc = tf_crc16_update(dec->calc_crc, b);
			if (dec->expected_len > TF_MAX_PAYLOAD ||
			    dec->expected_len > dec->buf_size) {
				/* oversized — discard and resync */
				dec->state = TF_RX_SOF;
			} else {
				dec->state = TF_RX_TYPE;
			}
			break;

		case TF_RX_TYPE:
			dec->type = b;
			dec->calc_crc = tf_crc16_update(dec->calc_crc, b);
			if (b == 0) {
				/* type 0 reserved — reject */
				dec->state = TF_RX_SOF;
			} else {
				dec->state = TF_RX_ID_HI;
			}
			break;

		case TF_RX_ID_HI:
			dec->id = (uint16_t)b << 8;
			dec->calc_crc = tf_crc16_update(dec->calc_crc, b);
			dec->state = TF_RX_ID_LO;
			break;

		case TF_RX_ID_LO:
			dec->id |= b;
			dec->calc_crc = tf_crc16_update(dec->calc_crc, b);
			if (dec->expected_len == 0) {
				dec->state = TF_RX_CRC_HI;
			} else {
				dec->bytes_in_payload = 0;
				dec->state = TF_RX_PAYLOAD;
			}
			break;

		case TF_RX_PAYLOAD:
			dec->buf[dec->bytes_in_payload++] = b;
			dec->calc_crc = tf_crc16_update(dec->calc_crc, b);
			if (dec->bytes_in_payload == dec->expected_len) {
				dec->state = TF_RX_CRC_HI;
			}
			break;

		case TF_RX_CRC_HI:
			dec->rx_crc = (uint16_t)b << 8;
			dec->state = TF_RX_CRC_LO;
			break;

		case TF_RX_CRC_LO:
			dec->rx_crc |= b;
			if (dec->rx_crc == dec->calc_crc) {
				emit(dec);
			}
			/* else: silently drop and resync */
			dec->state = TF_RX_SOF;
			break;
		}
	}
}
