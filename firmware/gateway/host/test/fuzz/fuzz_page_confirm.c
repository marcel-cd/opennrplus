// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/page_confirm.c with random input: forms, tokens and
 * button presses in any order and at any pace. The input: per step what
 * happens (1), how much later (2, in ms), and what that step needs — a
 * form's token (16) and random octet (1), or a token as a browser sends
 * it (its kind 1, then for a made-up one its length 1 and its text). */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/setup_page/page_confirm.h"

static page_confirm_t c;
/* What must be so, kept beside it. */
static unsigned int m_presses; /* counted since they were last looked at */
static bool m_confirmed;       /* the presses confirmed the action that waits */
static bool m_file;            /* its file was not fetched yet */

/* A token as a request brings it: the action's own, that one with one
 * character changed, any text, or none. *own: it is the action's. */
static char *token_text(struct fuzz_in *in, bool *own)
{
	uint8_t kind = fuzz_u8(in) % 4U;
	char *t = malloc(PAGE_TOKEN_HEX);

	FUZZ_CHECK(t != NULL);
	page_confirm_text(c.token, t);
	*own = kind == 0U;
	if (kind == 1U) {
		size_t at = fuzz_u8(in) % (PAGE_TOKEN_HEX - 1U);

		t[at] = t[at] == '0' ? '1' : '0';
	} else if (kind == 2U) {
		uint8_t text[2U * PAGE_TOKEN_HEX];
		size_t n = fuzz_bytes(in, text, fuzz_u8(in) % sizeof(text));
		char *made = fuzz_text(text, n);

		*own = strcmp(made, t) == 0;
		free(t);
		return made;
	} else if (kind == 3U) {
		free(t);
		return NULL;
	}
	return t;
}

static void begin(struct fuzz_in *in, int64_t now)
{
	page_confirm_t was = c;
	uint8_t token[PAGE_TOKEN_LEN];

	fuzz_fill(in, token, sizeof(token));
	if (!page_confirm_begin(&c, token, fuzz_u8(in), now)) {
		/* Another one is not finished: nothing of it changes. */
		FUZZ_CHECK(memcmp(&c, &was, sizeof(c)) == 0);
		return;
	}
	/* 3 to 5 presses, and another number than the last action's. */
	FUZZ_CHECK(c.want >= PAGE_PRESSES_MIN && c.want <= PAGE_PRESSES_MAX && c.want != was.want);
	FUZZ_CHECK(c.state == PAGE_WAITING && memcmp(c.token, token, sizeof(token)) == 0);
	m_presses = 0;
	m_confirmed = false;
	m_file = false;
}

/* A request with a token: only the action's own gets its state or its
 * file, the file once; every other one gets nothing and changes nothing. */
static void with_token(struct fuzz_in *in, bool fetch, int64_t now)
{
	page_confirm_t was = c;
	bool own;
	char *t = token_text(in, &own);

	if (fetch) {
		bool got = page_confirm_fetch(&c, t, now);

		FUZZ_CHECK(!got || (own && m_file && was.state == PAGE_FILE));
		m_file = m_file && !got;
	} else {
		page_state_t st = page_confirm_look(&c, t, now);

		FUZZ_CHECK(st == PAGE_NONE || own);
	}
	if (!own) {
		FUZZ_CHECK(memcmp(&c, &was, sizeof(c)) == 0);
	}
	free(t);
}

static void count(int64_t now)
{
	uint8_t want = c.want;
	bool down = c.down;
	page_count_t n = page_confirm_count(&c, now);

	if (n == PAGE_COUNT_CONFIRMED) {
		/* Exactly as many presses as only the asking browser knows. */
		FUZZ_CHECK(m_presses == want && want >= PAGE_PRESSES_MIN && !m_confirmed);
		m_confirmed = true;
	} else if (n == PAGE_COUNT_JOIN) {
		FUZZ_CHECK(m_presses == 1U);
	}
	m_presses = down ? m_presses : 0U;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	int64_t now = 1000000;

	memset(&c, 0, sizeof(c));
	m_presses = 0;
	m_confirmed = false;
	m_file = false;
	while (in.left > 0U) {
		uint8_t what = fuzz_u8(&in) % 11U;

		now += (int64_t)fuzz_u16(&in) * 1000;
		switch (what) {
		case 0: begin(&in, now); break;
		case 1: (void)page_confirm_down(&c, now); break;
		case 2: m_presses += page_confirm_up(&c) ? 1U : 0U; break;
		case 3: page_confirm_held(&c); m_presses = 0; break;
		case 4: count(now); break;
		case 5:
			/* Carried out once, and only what the presses confirmed. */
			if (page_confirm_take(&c, now)) {
				FUZZ_CHECK(m_confirmed);
				m_confirmed = false;
			}
			break;
		case 6: {
			bool file = (fuzz_u8(&in) & 1U) != 0U;

			m_file = c.state == PAGE_RUNNING ? file : m_file; /* done once */
			page_confirm_done(&c, file, now);
			break;
		}
		case 7: with_token(&in, false, now); break;
		case 8: with_token(&in, true, now); break;
		case 9:
			if (page_confirm_over(&c, now)) {
				FUZZ_CHECK(c.state == PAGE_NONE);
				m_confirmed = false;
				m_file = false;
			}
			break;
		default:
			FUZZ_CHECK(page_confirm_left_s(&c, now) <= PAGE_CONFIRM_US / 1000000);
			break;
		}
		FUZZ_CHECK(c.presses <= PAGE_PRESSES_MAX + 1U);
	}
	return 0;
}
