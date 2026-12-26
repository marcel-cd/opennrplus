// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   page_confirm.c
 */
#include "page_confirm.h"

#include <stddef.h>
#include <string.h>

/* The state as it is now: one whose time is over counts as none. */
static page_state_t state_at(const page_confirm_t *c, int64_t now)
{
	return c->state == PAGE_RUNNING || now < c->until_us ? c->state : PAGE_NONE;
}

static void enter(page_confirm_t *c, page_state_t state, int64_t now)
{
	c->state = state;
	c->until_us = now + PAGE_CONFIRM_US;
	c->presses = 0U;
	c->down = false;
	c->read = false;
}

/* 3 to 5, and another one than the last action's: presses for that one
 * that come late confirm nothing now. */
static uint8_t draw(uint8_t last, uint8_t random)
{
	uint8_t n = PAGE_PRESSES_MAX - PAGE_PRESSES_MIN + 1U;

	if (last < PAGE_PRESSES_MIN || last > PAGE_PRESSES_MAX) {
		return (uint8_t)(PAGE_PRESSES_MIN + random % n);
	}
	return (uint8_t)(PAGE_PRESSES_MIN +
			 (last - PAGE_PRESSES_MIN + 1U + random % (n - 1U)) % n);
}

void page_confirm_text(const uint8_t token[PAGE_TOKEN_LEN], char out[PAGE_TOKEN_HEX])
{
	static const char hex[] = "0123456789abcdef";

	for (size_t i = 0; i < PAGE_TOKEN_LEN; i++) {
		out[2U * i] = hex[token[i] >> 4];
		out[2U * i + 1U] = hex[token[i] & 0x0fU];
	}
	out[2U * PAGE_TOKEN_LEN] = '\0';
}

/* The token's text is this action's. Every character is looked at: the
 * time it takes tells nothing about how many were right. */
static bool is_token(const page_confirm_t *c, const char *token)
{
	char own[PAGE_TOKEN_HEX];
	unsigned int diff = 0;

	if (token == NULL || strlen(token) != PAGE_TOKEN_HEX - 1U) {
		return false;
	}
	page_confirm_text(c->token, own);
	for (size_t i = 0; i < PAGE_TOKEN_HEX - 1U; i++) {
		diff |= (unsigned int)((unsigned char)token[i] ^ (unsigned char)own[i]);
	}
	return diff == 0U;
}

bool page_confirm_begin(page_confirm_t *c, const uint8_t token[PAGE_TOKEN_LEN], uint8_t random,
			int64_t now)
{
	page_state_t st = state_at(c, now);
	bool shown = c->read || c->until_us - now <= PAGE_CONFIRM_US - PAGE_READ_US;

	if (st != PAGE_NONE && !(st == PAGE_DONE && shown)) {
		return false;
	}
	memcpy(c->token, token, PAGE_TOKEN_LEN);
	c->want = draw(c->want, random);
	enter(c, PAGE_WAITING, now);
	return true;
}

bool page_confirm_down(page_confirm_t *c, int64_t now)
{
	c->down = state_at(c, now) == PAGE_WAITING;
	return c->down;
}

bool page_confirm_up(page_confirm_t *c)
{
	bool counts = c->down;

	c->down = false;
	if (counts && c->presses <= PAGE_PRESSES_MAX) { /* one too many stays too many */
		c->presses++;
	}
	return counts;
}

void page_confirm_held(page_confirm_t *c)
{
	c->presses = 0U;
	c->down = false;
}

page_count_t page_confirm_count(page_confirm_t *c, int64_t now)
{
	uint8_t n = c->presses;

	if (c->down) {
		return PAGE_COUNT_NOTHING; /* one more is under way */
	}
	c->presses = 0U;
	if (n == 1U) {
		return PAGE_COUNT_JOIN;
	}
	if (n == 0U || n != c->want || state_at(c, now) != PAGE_WAITING) {
		return PAGE_COUNT_NOTHING;
	}
	enter(c, PAGE_PRESSED, now);
	return PAGE_COUNT_CONFIRMED;
}

bool page_confirm_take(page_confirm_t *c, int64_t now)
{
	if (state_at(c, now) != PAGE_PRESSED) {
		return false;
	}
	enter(c, PAGE_RUNNING, now);
	return true;
}

void page_confirm_done(page_confirm_t *c, bool file, int64_t now)
{
	if (c->state == PAGE_RUNNING) {
		enter(c, file ? PAGE_FILE : PAGE_DONE, now);
	}
}

page_state_t page_confirm_look(page_confirm_t *c, const char *token, int64_t now)
{
	page_state_t st = state_at(c, now);

	if (st == PAGE_NONE || !is_token(c, token)) {
		return PAGE_NONE;
	}
	c->read = c->read || st == PAGE_DONE;
	return st;
}

bool page_confirm_fetch(page_confirm_t *c, const char *token, int64_t now)
{
	if (page_confirm_look(c, token, now) != PAGE_FILE) {
		return false;
	}
	enter(c, PAGE_DONE, now);
	return true;
}

uint32_t page_confirm_left_s(const page_confirm_t *c, int64_t now)
{
	return state_at(c, now) == PAGE_WAITING
		       ? (uint32_t)((c->until_us - now + 999999) / 1000000)
		       : 0U;
}

bool page_confirm_over(page_confirm_t *c, int64_t now)
{
	uint8_t want = c->want, presses = c->presses;
	bool down = c->down;

	if (c->state == PAGE_NONE || state_at(c, now) != PAGE_NONE) {
		return false;
	}
	memset(c, 0, sizeof(*c));
	c->want = want;       /* the next action's is another one */
	c->presses = presses; /* one press alone still lets a node join */
	c->down = down;
	return true;
}
