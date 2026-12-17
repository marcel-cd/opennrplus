// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * slip.c — SLIP (RFC 1055) framing with a CRC-16/CCITT-FALSE over the
 * unescaped frame, little-endian, before the END byte
 * (doc/gateway/host-link.org). The decoder runs on the link work queue
 * only.
 */

#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/crc.h>

#include "link_priv.h"

#define SLIP_END     0xC0U
#define SLIP_ESC     0xDBU
#define SLIP_ESC_END 0xDCU
#define SLIP_ESC_ESC 0xDDU

/* SLIP decoder (link work queue only). */
static uint8_t rx_frame[FRAME_MAX + CRC_LEN];
static size_t rx_len;
static bool rx_esc;
static bool rx_overflow;

/* ---- Encode ------------------------------------------------------------------- */

static size_t slip_put(uint8_t *out, size_t pos, uint8_t b)
{
	if (b == SLIP_END) {
		out[pos++] = SLIP_ESC;
		out[pos++] = SLIP_ESC_END;
	} else if (b == SLIP_ESC) {
		out[pos++] = SLIP_ESC;
		out[pos++] = SLIP_ESC_ESC;
	} else {
		out[pos++] = b;
	}
	return pos;
}

size_t link_slip_encode(uint8_t *out, const uint8_t *frame, size_t len, const uint8_t *more,
			size_t more_len)
{
	/* CRC-16/CCITT-FALSE over the unescaped frame, little-endian. */
	uint16_t crc = crc16_itu_t(crc16_itu_t(0xFFFF, frame, len), more, more_len);
	size_t pos = 0;

	out[pos++] = SLIP_END;
	for (size_t i = 0; i < len; i++) {
		pos = slip_put(out, pos, frame[i]);
	}
	for (size_t i = 0; i < more_len; i++) {
		pos = slip_put(out, pos, more[i]);
	}
	pos = slip_put(out, pos, (uint8_t)(crc & 0xFFU));
	pos = slip_put(out, pos, (uint8_t)(crc >> 8));
	out[pos++] = SLIP_END;
	return pos;
}

/* ---- Decode + CRC ------------------------------------------------------------- */

static void frame_end(void)
{
	if (rx_overflow) {
		link_counters.rx_overflows++;
	} else if (rx_len > CRC_LEN) {
		size_t len = rx_len - CRC_LEN;
		uint16_t want = sys_get_le16(&rx_frame[len]);

		if (crc16_itu_t(0xFFFF, rx_frame, len) == want) {
			link_dispatch(rx_frame, len);
		} else {
			link_counters.crc_errors++;
		}
	} else if (rx_len > 0) {
		link_counters.crc_errors++; /* too short to carry a CRC */
	}
	rx_len = 0;
	rx_esc = false;
	rx_overflow = false;
}

void link_slip_decode_byte(uint8_t b)
{
	if (b == SLIP_END) {
		frame_end();
		return;
	}
	if (rx_esc) {
		rx_esc = false;
		b = (b == SLIP_ESC_END) ? SLIP_END : (b == SLIP_ESC_ESC) ? SLIP_ESC : b;
	} else if (b == SLIP_ESC) {
		rx_esc = true;
		return;
	}
	if (rx_len < sizeof(rx_frame)) {
		rx_frame[rx_len++] = b;
	} else {
		rx_overflow = true;
	}
}
