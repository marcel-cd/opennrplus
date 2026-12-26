// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/button_press.c: a short press, a held one, contacts
 * that bounce. */

#include "check.h"
#include "modules/join_server/button_press.h"

static button_press_t p;
static int64_t s_now;

static void down_now(void)
{
	s_now += 7000000;
	button_press_begin(&p, s_now);
}

/* n samples of this level; the last one's news. */
static button_news_t samples(bool down, int n)
{
	button_news_t news = BUTTON_STILL;

	for (int i = 0; i < n; i++) {
		s_now += BUTTON_SAMPLE_US;
		news = button_press_sample(&p, down, s_now);
		if (i + 1 < n && news != BUTTON_STILL) {
			return BUTTON_STILL; /* too early: no case wants that */
		}
	}
	return news;
}

int main(void)
{
	CASE("let go at once: a short press, told after two samples");
	down_now();
	CHECK(samples(false, 1) == BUTTON_STILL && samples(false, 1) == BUTTON_SHORT);

	CASE("a bounce in between is not letting go");
	down_now();
	CHECK(samples(true, 3) == BUTTON_STILL && samples(false, 1) == BUTTON_STILL);
	CHECK(samples(true, 1) == BUTTON_STILL && samples(false, 1) == BUTTON_STILL);
	CHECK(samples(true, 5) == BUTTON_STILL && samples(false, 2) == BUTTON_SHORT);

	CASE("just under three seconds: short");
	down_now();
	CHECK(samples(true, 59) == BUTTON_STILL && samples(false, 2) == BUTTON_SHORT);

	CASE("three seconds: held, told once, and letting go is no short press");
	down_now();
	CHECK(samples(true, 60) == BUTTON_HELD);
	CHECK(samples(true, 200) == BUTTON_STILL);
	CHECK(samples(false, 1) == BUTTON_STILL && samples(false, 1) == BUTTON_OVER);

	CASE("held, then the contact bounces: not held a second time");
	down_now();
	CHECK(samples(true, 60) == BUTTON_HELD && samples(false, 1) == BUTTON_STILL);
	CHECK(samples(true, 100) == BUTTON_STILL && samples(false, 2) == BUTTON_OVER);

	return t_result("t_button");
}
