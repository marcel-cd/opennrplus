// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   smp_frame.c
 * @brief  SMP over a serial line: packets, base64 lines and the receiver
 *         (smp_frame.h). What MCUboot's boot_serial.c does on its side:
 *         boot_serial_output() writes, boot_serial_in_dec() reads.
 */
#include "smp_frame.h"

/* CRC-16/XMODEM: the same as the node update file's (crc16_itu_t with
 * seed 0 in MCUboot). */
#include "modules/update/update_file.h"

/* The start of a packet's first line and of the next ones (MCUboot's
 * SHELL_NLIP_PKT_START and SHELL_NLIP_DATA_START). */
#define START_PKT1  0x06u
#define START_PKT2  0x09u
#define START_DATA1 0x04u
#define START_DATA2 0x14u

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t smp_seal(uint8_t *pkt, uint8_t op, uint16_t group, uint8_t seq, uint8_t id,
		size_t body_len)
{
	size_t msg_len = SMP_HDR_LEN + body_len;  /* header and body */
	uint8_t *h = &pkt[2];
	uint16_t crc;

	pkt[0] = (uint8_t)((msg_len + 2u) >> 8);  /* what follows: message and CRC */
	pkt[1] = (uint8_t)(msg_len + 2u);
	h[0] = op;                                /* SMP version 0 in bits 3-4 */
	h[1] = 0;
	h[2] = (uint8_t)(body_len >> 8);
	h[3] = (uint8_t)body_len;
	h[4] = (uint8_t)(group >> 8);
	h[5] = (uint8_t)group;
	h[6] = seq;
	h[7] = id;
	crc = update_crc16(0, h, msg_len);
	h[msg_len] = (uint8_t)(crc >> 8);
	h[msg_len + 1u] = (uint8_t)crc;
	return body_len + SMP_OVERHEAD;
}

size_t smp_b64_encode(const uint8_t *in, size_t n, char *out)
{
	size_t o = 0;

	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)in[i] << 16;
		size_t left = n - i;

		if (left > 1) v |= (uint32_t)in[i + 1] << 8;
		if (left > 2) v |= in[i + 2];
		out[o++] = B64[(v >> 18) & 0x3f];
		out[o++] = B64[(v >> 12) & 0x3f];
		out[o++] = left > 1 ? B64[(v >> 6) & 0x3f] : '=';
		out[o++] = left > 2 ? B64[v & 0x3f] : '=';
	}
	return o;
}

static int b64_value(char c)
{
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

int smp_b64_decode(const char *in, size_t n, uint8_t *out, size_t cap)
{
	size_t o = 0;

	if (n % 4u != 0) return -1;
	for (size_t i = 0; i < n; i += 4) {
		bool last = i + 4u == n;
		int pad = 0;
		uint32_t v = 0;

		for (size_t k = 0; k < 4u; k++) {
			int d = b64_value(in[i + k]);

			/* '=' only at the end of the last group: "xx==" or "xxx=" */
			if (d < 0) {
				if (in[i + k] != '=' || !last || k < 2u) return -1;
				if (k == 2u && in[i + 3] != '=') return -1;
				d = 0;
				pad++;
			}
			v = v << 6 | (uint32_t)d;
		}
		if (o + 3u - (size_t)pad > cap) return -1;
		out[o++] = (uint8_t)(v >> 16);
		if (pad < 2) out[o++] = (uint8_t)(v >> 8);
		if (pad < 1) out[o++] = (uint8_t)v;
	}
	return (int)o;
}

/* The octets of one line: 124 base64 characters are 93 octets, so the
 * text of the whole packet is the lines' texts one after the other. */
#define LINE_OCTETS (SMP_LINE_CHARS / 4u * 3u)

size_t smp_lines(const uint8_t *pkt, size_t n, char *out, size_t cap)
{
	size_t o = 0;

	if (cap < SMP_LINES_LEN(n)) return 0;
	for (size_t at = 0; at < n; at += LINE_OCTETS) {
		size_t len = n - at < LINE_OCTETS ? n - at : LINE_OCTETS;

		out[o++] = (char)(at == 0 ? START_PKT1 : START_DATA1);
		out[o++] = (char)(at == 0 ? START_PKT2 : START_DATA2);
		o += smp_b64_encode(&pkt[at], len, &out[o]);
		out[o++] = '\n';
	}
	return o;
}

void smp_rx_reset(smp_rx_t *rx)
{
	rx->line_len = 0;
	rx->line_over = false;
	rx->pkt_len = 0;
	rx->in_pkt = false;
}

/* A whole packet in rx->pkt: its CRC and lengths checked, its header out. */
static bool take_packet(smp_rx_t *rx, smp_msg_t *msg)
{
	const uint8_t *m = &rx->pkt[2];
	size_t msg_len = rx->pkt_len - 2u; /* header, body, CRC */
	size_t body_len;

	rx->in_pkt = false;
	if (msg_len < SMP_HDR_LEN + 2u || update_crc16(0, m, msg_len) != 0) return false;
	body_len = msg_len - SMP_HDR_LEN - 2u;
	if (((size_t)m[2] << 8 | m[3]) != body_len) return false;
	msg->op = m[0] & 0x07u;
	msg->flags = m[1];
	msg->group = (uint16_t)(m[4] << 8 | m[5]);
	msg->seq = m[6];
	msg->id = m[7];
	msg->body = &m[SMP_HDR_LEN];
	msg->body_len = body_len;
	return true;
}

/* A line (without its '\n'): the start of a packet or its next part. */
static bool take_line(smp_rx_t *rx, smp_msg_t *msg)
{
	const uint8_t *l = rx->line;
	size_t n = rx->line_len;
	int got;

	if (n < 2u) return false;
	if (l[0] == START_PKT1 && l[1] == START_PKT2) {
		rx->in_pkt = true;
		rx->pkt_len = 0;
	} else if (!(l[0] == START_DATA1 && l[1] == START_DATA2) || !rx->in_pkt) {
		return false; /* not ours, or the rest of a packet whose start was lost */
	}
	got = smp_b64_decode((const char *)&l[2], n - 2u, &rx->pkt[rx->pkt_len],
			     sizeof(rx->pkt) - rx->pkt_len);
	if (got < 0) {
		rx->in_pkt = false;
		return false;
	}
	rx->pkt_len += (size_t)got;
	if (rx->pkt_len < 2u) return false;

	size_t want = (size_t)rx->pkt[0] << 8 | rx->pkt[1];

	if (rx->pkt_len - 2u < want) return false; /* more lines to come */
	if (rx->pkt_len - 2u > want) {
		rx->in_pkt = false;
		return false;
	}
	return take_packet(rx, msg);
}

bool smp_rx_byte(smp_rx_t *rx, uint8_t c, smp_msg_t *msg)
{
	if (c == '\n') {
		bool whole = !rx->line_over && take_line(rx, msg);

		rx->line_len = 0;
		rx->line_over = false;
		return whole;
	}
	if (rx->line_len < sizeof(rx->line)) {
		rx->line[rx->line_len++] = c;
	} else {
		rx->line_over = true;
	}
	return false;
}
