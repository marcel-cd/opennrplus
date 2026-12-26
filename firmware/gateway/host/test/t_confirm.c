// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/setup_page/page_confirm.c: an action of the setup page happens
 * only after as many presses of the gateway's button as the browser that
 * asked was told. The hostile cases: a guessed token, a second action,
 * presses too late or for something else — while a stranger's action
 * waits —, a token used twice. */

#include <string.h>

#include "check.h"
#include "modules/setup_page/page_confirm.h"

#define S 1000000LL

static const uint8_t kMine[PAGE_TOKEN_LEN] = {0x00, 0x01, 0x7f, 0x80, 0xff, 5, 6, 7,
                                              8, 9, 10, 11, 12, 13, 14, 15};
static const uint8_t kTheirs[PAGE_TOKEN_LEN] = {0xee};

static page_confirm_t c;
static char mine[PAGE_TOKEN_HEX], theirs[PAGE_TOKEN_HEX];

/* One action of mine waits since second 100. */
static void waiting(void)
{
	memset(&c, 0, sizeof(c));
	(void)page_confirm_begin(&c, kMine, 0, 100 * S);
}

/* n short presses from `at` on, half a second apart; what they meant. */
static page_count_t presses(unsigned int n, int64_t at)
{
	for (unsigned int i = 0; i < n; i++) {
		(void)page_confirm_down(&c, at + i * S / 2);
		(void)page_confirm_up(&c);
	}
	return page_confirm_count(&c, at + n * S / 2 + PAGE_GAP_US);
}

/* As many as the action wants. */
static bool press(int64_t at)
{
	return presses(c.want, at) == PAGE_COUNT_CONFIRMED;
}

static void one_action(void)
{
	CASE("a form alone: it waits, nothing is carried out");
	waiting();
	CHECK(page_confirm_look(&c, mine, 101 * S) == PAGE_WAITING);
	CHECK(page_confirm_left_s(&c, 100 * S) == 60 && page_confirm_left_s(&c, 101 * S + 1) == 59);
	CHECK(!page_confirm_take(&c, 101 * S));

	CASE("a short press: carried out once, its result for its token");
	CHECK(press(110 * S) && page_confirm_look(&c, mine, 111 * S) == PAGE_PRESSED);
	CHECK(page_confirm_left_s(&c, 111 * S) == 0);
	CHECK(page_confirm_take(&c, 111 * S) && !page_confirm_take(&c, 111 * S));
	CHECK(page_confirm_look(&c, mine, 112 * S) == PAGE_RUNNING);
	page_confirm_done(&c, false, 115 * S);
	CHECK(page_confirm_look(&c, mine, 116 * S) == PAGE_DONE && !page_confirm_take(&c, 116 * S));

	CASE("a press afterwards is nobody's: it opens joining");
	CHECK(!page_confirm_down(&c, 117 * S) && !page_confirm_up(&c));

	CASE("one that runs for longer than a minute is not taken away");
	waiting();
	CHECK(press(110 * S) && page_confirm_take(&c, 111 * S));
	CHECK(!page_confirm_over(&c, 900 * S) && !page_confirm_begin(&c, kTheirs, 0, 900 * S));
	page_confirm_done(&c, false, 901 * S);
	CHECK(page_confirm_look(&c, mine, 902 * S) == PAGE_DONE);

	CASE("a result that was never asked for goes after a minute");
	CHECK(!page_confirm_over(&c, 960 * S) && page_confirm_over(&c, 961 * S));
	CHECK(page_confirm_look(&c, mine, 961 * S) == PAGE_NONE && !page_confirm_over(&c, 962 * S));
}

static void the_button(void)
{
	CASE("a press without a waiting action: it opens joining at once, confirms nothing");
	memset(&c, 0, sizeof(c));
	CHECK(!page_confirm_down(&c, 100 * S) && !page_confirm_up(&c));
	CHECK(page_confirm_count(&c, 102 * S) == PAGE_COUNT_NOTHING);

	CASE("three to five presses, each of them drawn");
	unsigned int drawn = 0;

	for (int r = 0; r < 256; r++) {
		memset(&c, 0, sizeof(c));
		CHECK(page_confirm_begin(&c, kMine, (uint8_t)r, 100 * S));
		CHECK(c.want >= 3 && c.want <= 5);
		drawn |= 1U << c.want;
	}
	CHECK(drawn == 0x38U);

	CASE("any other number confirms nothing, and the right one still does");
	waiting();
	for (unsigned int n = 0; n < 20; n++) {
		CHECK(n == c.want || presses(n, 110 * S) != PAGE_COUNT_CONFIRMED);
	}
	CHECK(page_confirm_look(&c, mine, 111 * S) == PAGE_WAITING && !page_confirm_take(&c, 111 * S));
	CHECK(press(112 * S) && page_confirm_take(&c, 116 * S));

	CASE("one press alone, whoever's action waits: a node may join, nothing else");
	waiting();
	CHECK(page_confirm_down(&c, 110 * S) && page_confirm_up(&c));
	CHECK(page_confirm_count(&c, 112 * S) == PAGE_COUNT_JOIN);
	CHECK(page_confirm_count(&c, 114 * S) == PAGE_COUNT_NOTHING);
	CHECK(page_confirm_look(&c, mine, 114 * S) == PAGE_WAITING);

	CASE("... also when the action's time ends before the press is counted");
	waiting();
	CHECK(page_confirm_down(&c, 159 * S) && page_confirm_up(&c) && page_confirm_over(&c, 160 * S));
	CHECK(page_confirm_count(&c, 161 * S) == PAGE_COUNT_JOIN);

	CASE("the button is down when they are to be counted: not yet");
	waiting();
	CHECK(page_confirm_down(&c, 110 * S) && page_confirm_up(&c));
	CHECK(page_confirm_down(&c, 111 * S));
	CHECK(page_confirm_count(&c, 112 * S) == PAGE_COUNT_NOTHING);
	CHECK(page_confirm_up(&c) && presses(c.want - 2U, 113 * S) == PAGE_COUNT_CONFIRMED);

	CASE("the presses after the timeout: nothing is carried out");
	waiting();
	CHECK(!press(160 * S) && !page_confirm_take(&c, 165 * S));
	CHECK(page_confirm_look(&c, mine, 165 * S) == PAGE_NONE && page_confirm_over(&c, 165 * S));

	CASE("begun before, the last one counted after the timeout: nothing is carried out");
	waiting();
	CHECK(!press(160 * S - S) && !page_confirm_take(&c, 160 * S));

	CASE("held for three seconds: that opens the page, it confirms nothing");
	waiting();
	(void)page_confirm_down(&c, 109 * S);
	(void)page_confirm_up(&c);
	CHECK(page_confirm_down(&c, 110 * S));
	page_confirm_held(&c);
	CHECK(!page_confirm_up(&c) && page_confirm_count(&c, 115 * S) == PAGE_COUNT_NOTHING);
	CHECK(page_confirm_look(&c, mine, 115 * S) == PAGE_WAITING);

	CASE("the button was down already when the action came: that press does not count");
	memset(&c, 0, sizeof(c));
	CHECK(!page_confirm_down(&c, 99 * S) && page_confirm_begin(&c, kTheirs, 0, 100 * S));
	CHECK(!page_confirm_up(&c) && page_confirm_count(&c, 102 * S) == PAGE_COUNT_NOTHING);

	CASE("confirmed, and nobody could carry it out for a minute: not later either");
	waiting();
	CHECK(press(110 * S) && !page_confirm_take(&c, 175 * S) && page_confirm_over(&c, 175 * S));
}

/* The owner is at the button; a stranger in the LAN sends forms all the
 * time and gets the place as soon as it is free. */
static void a_stranger(void)
{
	CASE("the presses for mine come late, a stranger's took its place: not confirmed");
	for (int r = 0; r < 256; r++) {
		waiting();
		unsigned int told = c.want;

		CHECK(page_confirm_over(&c, 160 * S));
		CHECK(page_confirm_begin(&c, kTheirs, (uint8_t)r, 160 * S));
		CHECK(presses(told, 162 * S) != PAGE_COUNT_CONFIRMED);
		CHECK(page_confirm_look(&c, theirs, 170 * S) == PAGE_WAITING);
	}

	CASE("... or in the middle of them");
	waiting();
	(void)page_confirm_down(&c, 159 * S);
	(void)page_confirm_up(&c);
	(void)page_confirm_down(&c, 159 * S + S / 2);
	CHECK(page_confirm_begin(&c, kTheirs, 0, 160 * S));
	CHECK(!page_confirm_up(&c) && presses(1, 160 * S) == PAGE_COUNT_JOIN);
	CHECK(!page_confirm_take(&c, 163 * S));

	CASE("mine is done: the place is mine until its result was shown, ten seconds at most");
	waiting();
	CHECK(press(110 * S) && page_confirm_take(&c, 114 * S));
	page_confirm_done(&c, false, 115 * S);
	CHECK(!page_confirm_begin(&c, kTheirs, 0, 116 * S));
	CHECK(page_confirm_look(&c, theirs, 116 * S) == PAGE_NONE);
	CHECK(!page_confirm_begin(&c, kTheirs, 0, 117 * S));
	CHECK(page_confirm_look(&c, mine, 117 * S) == PAGE_DONE);
	unsigned int told = c.want;

	CHECK(page_confirm_begin(&c, kTheirs, 0, 118 * S));
	CASE("... and pressed again, to be sure: a stranger's action is not confirmed");
	CHECK(presses(told, 119 * S) != PAGE_COUNT_CONFIRMED && !page_confirm_take(&c, 124 * S));
	waiting();
	CHECK(press(110 * S) && page_confirm_take(&c, 114 * S));
	page_confirm_done(&c, false, 115 * S);
	CHECK(!page_confirm_begin(&c, kTheirs, 0, 124 * S));
	CHECK(page_confirm_begin(&c, kTheirs, 0, 125 * S));

	CASE("a node is to join while a stranger's action waits: it may, nothing else happens");
	memset(&c, 0, sizeof(c));
	CHECK(page_confirm_begin(&c, kTheirs, 0, 100 * S));
	CHECK(presses(1, 110 * S) == PAGE_COUNT_JOIN && presses(2, 120 * S) == PAGE_COUNT_NOTHING);
	CHECK(!page_confirm_take(&c, 125 * S));
}

static void second_action(void)
{
	CASE("another action while one waits, is pressed, runs or has its file: refused");
	waiting();
	CHECK(!page_confirm_begin(&c, kTheirs, 0, 101 * S));
	CHECK(press(110 * S) && !page_confirm_begin(&c, kTheirs, 0, 111 * S));
	CHECK(page_confirm_take(&c, 111 * S) && !page_confirm_begin(&c, kTheirs, 0, 112 * S));
	page_confirm_done(&c, true, 113 * S);
	CHECK(!page_confirm_begin(&c, kTheirs, 0, 114 * S));

	CASE("... and the refused one changes neither the first one's token nor its time");
	waiting();
	CHECK(!page_confirm_begin(&c, kTheirs, 0, 159 * S));
	CHECK(page_confirm_look(&c, theirs, 159 * S) == PAGE_NONE);
	CHECK(page_confirm_look(&c, mine, 159 * S) == PAGE_WAITING);
	CHECK(page_confirm_look(&c, mine, 160 * S) == PAGE_NONE);

	CASE("after the first one's end a new one waits, and the first one's token is dead");
	CHECK(page_confirm_begin(&c, kTheirs, 0, 160 * S));
	CHECK(page_confirm_look(&c, theirs, 161 * S) == PAGE_WAITING);
	CHECK(page_confirm_look(&c, mine, 161 * S) == PAGE_NONE);
}

static void tokens(void)
{
	char t[PAGE_TOKEN_HEX + 8];

	CASE("a token's text");
	CHECK(strcmp(mine, "00017f80ff05060708090a0b0c0d0e0f") == 0);

	CASE("wrong tokens learn nothing and get no file");
	waiting();
	CHECK(press(110 * S) && page_confirm_take(&c, 111 * S));
	page_confirm_done(&c, true, 112 * S);
	strcpy(t, mine);
	t[31] = 'e';
	CHECK(page_confirm_look(&c, t, 113 * S) == PAGE_NONE && !page_confirm_fetch(&c, t, 113 * S));
	strcpy(t, mine);
	t[31] = '\0'; /* a part of it */
	CHECK(page_confirm_look(&c, t, 113 * S) == PAGE_NONE);
	strcpy(t, mine);
	strcat(t, "0"); /* and more */
	CHECK(page_confirm_look(&c, t, 113 * S) == PAGE_NONE);
	CHECK(page_confirm_look(&c, "", 113 * S) == PAGE_NONE);
	CHECK(page_confirm_look(&c, NULL, 113 * S) == PAGE_NONE);
	CHECK(page_confirm_look(&c, theirs, 113 * S) == PAGE_NONE);

	CASE("the file: once, with its token");
	CHECK(page_confirm_look(&c, mine, 113 * S) == PAGE_FILE);
	CHECK(page_confirm_fetch(&c, mine, 113 * S) && !page_confirm_fetch(&c, mine, 113 * S));
	CHECK(page_confirm_look(&c, mine, 114 * S) == PAGE_DONE);

	CASE("the file, not fetched within a minute: gone");
	waiting();
	CHECK(press(110 * S) && page_confirm_take(&c, 111 * S));
	page_confirm_done(&c, true, 112 * S);
	CHECK(!page_confirm_fetch(&c, mine, 172 * S) && page_confirm_over(&c, 172 * S));

	CASE("no file before the press, and none for an action without one");
	waiting();
	CHECK(!page_confirm_fetch(&c, mine, 101 * S));
	CHECK(press(110 * S) && page_confirm_take(&c, 111 * S));
	page_confirm_done(&c, false, 112 * S);
	CHECK(!page_confirm_fetch(&c, mine, 113 * S));

	CASE("nothing ever waited: the empty slot has no token that fits");
	memset(&c, 0, sizeof(c));
	CHECK(page_confirm_look(&c, "00000000000000000000000000000000", 1) == PAGE_NONE);
	CHECK(page_confirm_left_s(&c, 1) == 0 && !page_confirm_over(&c, 1));
}

int main(void)
{
	page_confirm_text(kMine, mine);
	page_confirm_text(kTheirs, theirs);
	one_action();
	the_button();
	a_stranger();
	second_action();
	tokens();
	return t_result("t_confirm");
}
