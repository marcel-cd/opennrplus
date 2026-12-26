// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_ask.c: when the join server asks the cloud
 * for a member's join record, and when a member that does not answer
 * its updates gives up its place until it is heard again. */

#include <string.h>

#include "check.h"
#include "modules/join_server/join_ask.h"

static join_ask_t a;
static bool back; /* the last heard(): it had given up its place */

static const uint8_t *eui(unsigned int i)
{
	static uint8_t e[8] = {0x12, 0x85, 0x67, 0x37, 0x87, 0x26, 0, 0};

	e[6] = (uint8_t)(i >> 8);
	e[7] = (uint8_t)i;
	return e;
}

static join_ask_heard_t heard(const uint8_t *e, uint32_t now, bool may_ask)
{
	return join_ask_heard(&a, e, now, may_ask, &back);
}

/* n updates in a row without an answer; what the last one says. */
static join_ask_unanswered_t unanswered(const uint8_t *e, int n, uint32_t now, bool may_ask)
{
	join_ask_unanswered_t r = JOIN_ASK_GO_ON;

	for (int i = 0; i < n; i++) {
		r = join_ask_unanswered(&a, e, now, may_ask);
	}
	return r;
}

int main(void)
{
	const uint32_t t0 = 1000, every = JOIN_ASK_EVERY_S;
	uint8_t x[8], y[8];

	memcpy(x, eui(1), 8);
	memcpy(y, eui(2), 8);

	CASE("a member without a record: asked at once, then at most every 10 minutes");
	CHECK(heard(x, t0, true) == JOIN_ASK_UNKNOWN);
	CHECK(join_ask_no_record(&a, x, t0, true));
	CHECK(heard(x, t0 + 1, true) == JOIN_ASK_QUIET);
	CHECK(!join_ask_no_record(&a, x, t0 + 30, true));
	CHECK(heard(x, t0 + every - 1, true) == JOIN_ASK_QUIET);
	CHECK(heard(x, t0 + every, true) == JOIN_ASK_NOW);
	CHECK(heard(x, t0 + every + 5, true) == JOIN_ASK_QUIET);
	CHECK(heard(y, t0 + every + 5, true) == JOIN_ASK_UNKNOWN); /* another node */
	CHECK(!back && !join_ask_waits(&a, x));

	CASE("the cloud gave its record: not asked about when heard; it works: nothing noted");
	join_ask_given(&a, x);
	CHECK(heard(x, t0 + 3 * every, true) == JOIN_ASK_QUIET);
	join_ask_done(&a, x);
	CHECK(heard(x, t0 + 3 * every, true) == JOIN_ASK_UNKNOWN);

	CASE("without a broker session nothing is asked, and the question is not used up");
	memset(&a, 0, sizeof(a));
	CHECK(!join_ask_no_record(&a, x, t0, false));
	CHECK(heard(x, t0 + 1, false) == JOIN_ASK_QUIET);
	CHECK(heard(x, t0 + 2, true) == JOIN_ASK_NOW); /* the session is there */
	CHECK(heard(x, t0 + 3, true) == JOIN_ASK_QUIET);

	CASE("the cloud has none: said once per node, asked again after 10 minutes");
	CHECK(join_ask_none(&a, x, t0 + 4));
	CHECK(!join_ask_none(&a, x, t0 + 5));
	CHECK(heard(x, t0 + 2 + every, true) == JOIN_ASK_NOW);
	CHECK(!join_ask_none(&a, x, t0 + 3 + every));
	CHECK(join_ask_none(&a, y, t0 + 3 + every)); /* a node nothing was noted of */
	CHECK(!join_ask_none(&a, y, t0 + 4 + every));

	CASE("the cloud has none: a member that joins waits no longer, until it gives one");
	CHECK(join_ask_said_none(&a, x) && join_ask_said_none(&a, y));
	join_ask_given(&a, y);
	CHECK(!join_ask_said_none(&a, y));
	CHECK(!join_ask_said_none(&a, (const uint8_t[8]){9, 9, 9, 9, 9, 9, 9, 9}));

	CASE("five updates unanswered, the node not heard: it gives up its place, silently");
	memset(&a, 0, sizeof(a));
	CHECK(unanswered(x, 4, t0, true) == JOIN_ASK_GO_ON);
	CHECK(!join_ask_waits(&a, x));
	CHECK(unanswered(x, 1, t0 + 1, true) == JOIN_ASK_GAVE_UP);
	CHECK(join_ask_waits(&a, x));
	CHECK(!join_ask_waits(&a, y)); /* the others go on */

	CASE("heard again: it gets updates again, and the cloud is asked for its record");
	CHECK(heard(x, t0 + 5000, true) == JOIN_ASK_NOW);
	CHECK(back && !join_ask_waits(&a, x));
	CHECK(heard(x, t0 + 5001, true) == JOIN_ASK_QUIET);
	CHECK(!back);

	CASE("unanswered again: five more, then it waits; the question not within 10 minutes");
	CHECK(unanswered(x, 4, t0 + 5010, true) == JOIN_ASK_GO_ON);
	CHECK(heard(x, t0 + 5020, true) == JOIN_ASK_QUIET); /* heard meanwhile */
	CHECK(unanswered(x, 1, t0 + 5030, true) == JOIN_ASK_GAVE_UP); /* asked 30 s ago */
	CHECK(join_ask_waits(&a, x));
	CHECK(heard(x, t0 + 5040, true) == JOIN_ASK_QUIET && back);
	CHECK(unanswered(x, 5, t0 + 5050, true) == JOIN_ASK_GAVE_UP);
	CHECK(heard(x, t0 + 5000 + every, true) == JOIN_ASK_NOW && back);

	CASE("heard after the first one, the next unanswered too: the cloud is asked, once; after "
	     "five it gives up its place");
	memset(&a, 0, sizeof(a));
	CHECK(unanswered(x, 1, t0, true) == JOIN_ASK_GO_ON);
	CHECK(heard(x, t0 + 10, true) == JOIN_ASK_QUIET);
	CHECK(unanswered(x, 1, t0 + 20, true) == JOIN_ASK_GO_ON_ASK);
	CHECK(!join_ask_waits(&a, x)); /* its updates go on meanwhile */
	CHECK(unanswered(x, 2, t0 + 25, true) == JOIN_ASK_GO_ON); /* four so far */
	CHECK(unanswered(x, 1, t0 + 30, true) == JOIN_ASK_GAVE_UP); /* asked 10 s ago */
	CHECK(join_ask_waits(&a, x));
	CHECK(heard(x, t0 + 40, true) == JOIN_ASK_QUIET && back); /* back; asked 20 s ago */

	CASE("a message before the first unanswered update does not count");
	memset(&a, 0, sizeof(a));
	CHECK(heard(x, t0, true) == JOIN_ASK_UNKNOWN);
	CHECK(unanswered(x, 5, t0 + 1, true) == JOIN_ASK_GAVE_UP);

	CASE("an answer in between: the count starts again");
	memset(&a, 0, sizeof(a));
	CHECK(unanswered(x, 4, t0, true) == JOIN_ASK_GO_ON);
	join_ask_done(&a, x); /* it answered */
	CHECK(unanswered(x, 4, t0 + 2, true) == JOIN_ASK_GO_ON);
	CHECK(unanswered(x, 1, t0 + 4, true) == JOIN_ASK_GAVE_UP);

	CASE("a node that waits and answers after all, or joins here: it does not wait any more");
	join_ask_done(&a, x);
	CHECK(!join_ask_waits(&a, x));
	CHECK(heard(x, t0 + 5, true) == JOIN_ASK_UNKNOWN && !back);

	CASE("heard without a broker session: back, the question waits for five more unanswered");
	memset(&a, 0, sizeof(a));
	CHECK(unanswered(x, 5, t0, false) == JOIN_ASK_GAVE_UP);
	CHECK(heard(x, t0 + 1, false) == JOIN_ASK_QUIET && back);
	CHECK(unanswered(x, 4, t0 + 2, false) == JOIN_ASK_GO_ON);
	CHECK(heard(x, t0 + 3, false) == JOIN_ASK_QUIET && !back);
	CHECK(unanswered(x, 1, t0 + 4, true) == JOIN_ASK_GAVE_UP_ASK); /* the session is there */

	CASE("a record from the cloud: it gets updates again; if that one does not work either, "
	     "not asked again within 10 minutes");
	memset(&a, 0, sizeof(a));
	CHECK(join_ask_no_record(&a, x, t0, true));
	join_ask_given(&a, x);
	CHECK(unanswered(x, 1, t0 + 30, true) == JOIN_ASK_GO_ON);
	CHECK(heard(x, t0 + 40, true) == JOIN_ASK_QUIET);
	CHECK(unanswered(x, 4, t0 + 150, true) == JOIN_ASK_GAVE_UP); /* heard; asked 150 s ago */
	join_ask_given(&a, x); /* another record all the same */
	CHECK(!join_ask_waits(&a, x));
	CHECK(unanswered(x, 4, t0 + 200, true) == JOIN_ASK_GO_ON);

	CASE("every member of a full registry can wait to be heard; none loses its place there");
	memset(&a, 0, sizeof(a));
	for (unsigned int i = 0; i < JOIN_ASK_NODES; i++) {
		CHECK(unanswered(eui(300 + i), 5, t0, true) == JOIN_ASK_GAVE_UP);
	}
	CHECK(!join_ask_no_record(&a, x, t0 + 2 * every, true)); /* no room for a further node */
	CHECK(join_ask_waits(&a, eui(300)) && join_ask_waits(&a, eui(300 + JOIN_ASK_NODES - 1)));
	CHECK(heard(eui(300), t0 + 2 * every, true) == JOIN_ASK_NOW && back);

	CASE("the nodes asked about fill it: a further one waits for a question 10 minutes old");
	memset(&a, 0, sizeof(a));
	for (unsigned int i = 0; i < JOIN_ASK_NODES; i++) {
		CHECK(join_ask_no_record(&a, eui(100 + i), t0 + i, true));
	}
	CHECK(!join_ask_no_record(&a, x, t0 + 200, true));
	CHECK(heard(x, t0 + 200, true) == JOIN_ASK_UNKNOWN);
	CHECK(join_ask_unanswered(&a, x, t0 + 200, true) == JOIN_ASK_GO_ON); /* nowhere to count */
	CHECK(join_ask_no_record(&a, x, t0 + every, true)); /* in place of the oldest */
	CHECK(heard(eui(100), t0 + every, true) == JOIN_ASK_UNKNOWN);
	CHECK(heard(eui(101), t0 + every, true) == JOIN_ASK_QUIET);

	CASE("a count of unanswered updates gives way to a node without a record");
	memset(&a, 0, sizeof(a));
	for (unsigned int i = 0; i < JOIN_ASK_NODES; i++) {
		CHECK(join_ask_unanswered(&a, eui(500 + i), t0, true) == JOIN_ASK_GO_ON);
	}
	CHECK(join_ask_no_record(&a, x, t0 + 1, true));

	return t_result("t_ask");
}
