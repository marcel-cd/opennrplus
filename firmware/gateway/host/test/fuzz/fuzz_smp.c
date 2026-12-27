// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/radio_image/smp_frame.c and smp_cbor.c with random input: what
 * arrives on the radio's line while the host talks to its bootloader —
 * MCUboot's answers, the radio's own frames, noise. The input is that
 * line, octet for octet; every whole message's body is read as an answer.
 * Then an honest packet on the same line must still come through. */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/radio_image/smp_cbor.h"
#include "modules/radio_image/smp_frame.h"
#include "modules/update/update_file.h"

static smp_rx_t rx;

/* A message the receiver handed out: inside its buffer, its CRC good, and
 * its body read as an answer. */
static void look(const smp_msg_t *m)
{
	smp_answer_t a;

	FUZZ_CHECK(m->body >= rx.pkt + SMP_BODY_AT && m->body_len <= sizeof(rx.pkt) - SMP_OVERHEAD);
	FUZZ_CHECK(m->body + m->body_len + 2U <= rx.pkt + sizeof(rx.pkt));
	FUZZ_CHECK(update_crc16(0, m->body - SMP_HDR_LEN, SMP_HDR_LEN + m->body_len + 2U) == 0U);
	FUZZ_CHECK(m->op <= 7U);
	if (smp_cbor_answer(m->body, m->body_len, &a) == 0) {
		FUZZ_CHECK(strlen(a.version) < SMP_VERSION_MAX);
		FUZZ_CHECK(!a.slot0_hash || a.slot0);
		FUZZ_CHECK(!a.slot0 || a.images > 0U);
	}
}

/* The body as an answer, without the line around it; and written as an
 * upload's request, read back. */
static void bodies(const uint8_t *data, size_t size)
{
	uint8_t *body = fuzz_copy(data, size);
	uint8_t req[600];
	smp_answer_t a;
	uint32_t off = size > 4U ? (uint32_t)body[0] << 24 | body[1] << 16 | body[2] << 8 | body[3] : 0U;
	size_t n = size < 512U ? size : 512U;
	size_t len;

	memset(&a, 0xA5, sizeof(a));
	if (smp_cbor_answer(body, size, &a) == 0) {
		FUZZ_CHECK(strlen(a.version) < SMP_VERSION_MAX);
	}
	len = smp_cbor_upload(req, sizeof(req), off, body, n, (uint32_t)size);
	FUZZ_CHECK(len > n && len <= n + 29U);
	FUZZ_CHECK(smp_cbor_answer(req, len, &a) == 0 && a.has_off && a.off == off && !a.has_rc);
	FUZZ_CHECK(smp_cbor_upload(req, n + 28U, off, body, n, (uint32_t)size) == 0U);
	free(body);
}

/* An honest packet after whatever came: its lines in, the same message out. */
static void honest(const uint8_t *data, size_t size)
{
	uint8_t pkt[SMP_OVERHEAD + 300U];
	char lines[SMP_LINES_LEN(sizeof(pkt))];
	size_t body_len = size < 300U ? size : 300U, n, len;
	smp_msg_t m;
	bool got = false;

	memcpy(&pkt[SMP_BODY_AT], data, body_len);
	n = smp_seal(pkt, SMP_OP_WRITE + 1U, SMP_GROUP_IMAGE, 0x5A, SMP_ID_IMAGE_UPLOAD, body_len);
	FUZZ_CHECK(n == body_len + SMP_OVERHEAD);
	len = smp_lines(pkt, n, lines, sizeof(lines));
	FUZZ_CHECK(len == SMP_LINES_LEN(n));
	FUZZ_CHECK(smp_lines(pkt, n, lines, len - 1U) == 0U);
	(void)smp_rx_byte(&rx, '\n', &m); /* the line before ends */
	for (size_t i = 0; i < len; i++) {
		FUZZ_CHECK(!got);
		got = smp_rx_byte(&rx, (uint8_t)lines[i], &m);
	}
	FUZZ_CHECK(got && m.op == SMP_OP_WRITE + 1U && m.group == SMP_GROUP_IMAGE && m.seq == 0x5A &&
		   m.id == SMP_ID_IMAGE_UPLOAD && m.body_len == body_len &&
		   memcmp(m.body, data, body_len) == 0);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	smp_msg_t m;

	smp_rx_reset(&rx);
	for (size_t i = 0; i < size; i++) {
		if (smp_rx_byte(&rx, data[i], &m)) {
			look(&m);
		}
		FUZZ_CHECK(rx.line_len <= sizeof(rx.line) && rx.pkt_len <= sizeof(rx.pkt));
	}
	bodies(data, size);
	honest(data, size);
	return 0;
}
