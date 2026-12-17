// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   radio_image_smp.c
 * @brief  The requests of the radio's check to MCUboot's serial recovery
 *         (radio_image_priv.h; doc/gateway/update.org, "Its radio"): the
 *         image list and the upload, each request answered before the
 *         next goes.
 *
 * Every request has its own sequence number and only its answer counts:
 * answers to the image lists still on their way when the first one came
 * are dropped.
 */
#include "radio_image_priv.h"

#include <stdio.h>

#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "radio_image";

#define POLL_EVERY_MS 50u
#define POLL_FOR_MS   1000u
#define ANSWER_MS     2000u
#define TRIES         3u

#define ANY_SEQ (-1)

/* The request whose body is at w->pkt + SMP_BODY_AT out; *seq its
 * number. The body stays: another try seals it with a new number. */
static bool send(rimg_t *w, uint8_t op, uint8_t id, size_t body_len, uint8_t *seq)
{
	size_t n = smp_seal(w->pkt, op, SMP_GROUP_IMAGE, w->seq, id, body_len);
	size_t lines = smp_lines(w->pkt, n, w->lines, sizeof(w->lines));

	*seq = w->seq++;
	return lines > 0 && rimg_uart_send(w->lines, lines) == ESP_OK;
}

/* The answer to request (op, id, seq) within ms; seq ANY_SEQ: any. */
static bool answer(rimg_t *w, uint8_t op, uint8_t id, int seq, uint32_t ms, smp_answer_t *a)
{
	const int64_t until = esp_timer_get_time() + (int64_t)ms * 1000;
	smp_msg_t m;

	for (;;) {
		int64_t left_us = until - esp_timer_get_time();

		if (left_us <= 0 || !rimg_uart_msg(&w->rx, (uint32_t)(left_us / 1000) + 1u, &m)) {
			return false;
		}
		if (m.op == op + 1u && m.group == SMP_GROUP_IMAGE && m.id == id &&
		    (seq == ANY_SEQ || m.seq == (uint8_t)seq) &&
		    smp_cbor_answer(m.body, m.body_len, a) == 0) {
			return true;
		}
	}
}

/* A request and its answer: again after 2 s without one, three tries. */
static bool request(rimg_t *w, uint8_t op, uint8_t id, size_t body_len, smp_answer_t *a)
{
	for (unsigned t = 0; t < TRIES; t++) {
		uint8_t seq;

		if (send(w, op, id, body_len, &seq) && answer(w, op, id, seq, ANSWER_MS, a)) {
			return true;
		}
	}
	return false;
}

bool rimg_poll_list(rimg_t *w, smp_answer_t *a)
{
	const int64_t until = esp_timer_get_time() + (int64_t)POLL_FOR_MS * 1000;
	size_t body = smp_cbor_list(&w->pkt[SMP_BODY_AT], RIMG_BODY_MAX);

	while (esp_timer_get_time() < until) {
		uint8_t seq;

		/* Until MCUboot's UART is up the radio's RTS may hold ours: one
		 * request waiting is enough. */
		if (rimg_uart_tx_idle()) {
			(void)send(w, SMP_OP_READ, SMP_ID_IMAGE_LIST, body, &seq);
		}
		if (answer(w, SMP_OP_READ, SMP_ID_IMAGE_LIST, ANY_SEQ, POLL_EVERY_MS, a)) {
			return true;
		}
	}
	return false;
}

bool rimg_list(rimg_t *w, smp_answer_t *a)
{
	size_t body = smp_cbor_list(&w->pkt[SMP_BODY_AT], RIMG_BODY_MAX);

	return request(w, SMP_OP_READ, SMP_ID_IMAGE_LIST, body, a);
}

bool rimg_upload(rimg_t *w, const uint8_t *img, size_t len, char *why, size_t why_len)
{
	/* MCUboot says where to go on (its "off"): a piece it did not take
	 * whole comes again. Bounded, so a radio that keeps going back ends
	 * the upload. */
	size_t requests = 2u * (len / RIMG_CHUNK + 1u) + 8u;
	uint32_t off = 0;
	smp_answer_t a;

	while (off < len) {
		size_t n = len - off < RIMG_CHUNK ? len - off : RIMG_CHUNK;
		size_t body = smp_cbor_upload(&w->pkt[SMP_BODY_AT], RIMG_BODY_MAX, off, &img[off],
					      n, (uint32_t)len);

		if (body == 0 || requests-- == 0) {
			snprintf(why, why_len, "upload: no progress at %u", (unsigned)off);
			ESP_LOGE(TAG, "%s", why);
			return false;
		}
		if (!request(w, SMP_OP_WRITE, SMP_ID_IMAGE_UPLOAD, body, &a)) {
			snprintf(why, why_len, "upload: no answer at %u", (unsigned)off);
			ESP_LOGE(TAG, "%s", why);
			return false;
		}
		if (!a.has_rc || a.rc != 0 || !a.has_off || a.off > len) {
			snprintf(why, why_len, "upload: rc %d at %u", a.has_rc ? (int)a.rc : -1,
				 (unsigned)off);
			ESP_LOGE(TAG, "%s", why);
			return false;
		}
		off = a.off;
	}
	return true;
}
