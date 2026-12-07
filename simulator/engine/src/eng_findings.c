// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Findings (plan 9.2): what a run showed, in plain words, each naming
 * what to change. A "problem" is something that does not work; a "hint"
 * something a developer may want to know before it becomes one. One
 * finding per kind of trouble, with the nodes it concerns (eng_report.c
 * notes them while it goes through the nodes).
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "eng_priv.h"

/* One finding per kind of trouble, naming the nodes it concerns. */
static struct {
	unsigned int n;
	long worst;
	char names[96];
} bucket[R_N];
static bool emit;
static unsigned int *n_problems, *n_hints;

/* Node nd shows trouble r; `v` its value, `more_is_worse` which end counts. */
void find_note(enum eng_rule r, const struct eng_node *nd, long v, bool more_is_worse)
{
	size_t len = strlen(bucket[r].names);

	if (bucket[r].n == 0U || (more_is_worse ? v > bucket[r].worst : v < bucket[r].worst)) {
		bucket[r].worst = v;
	}
	bucket[r].n++;
	if (len + strlen(nd->name) + 8U < sizeof(bucket[r].names)) {
		(void)snprintf(&bucket[r].names[len], sizeof(bucket[r].names) - len, "%s%s",
			       len ? ", " : "", nd->name);
	} else if (len >= 3U && strcmp(&bucket[r].names[len - 3U], "...") != 0) {
		strcat(bucket[r].names, ", ...");
	}
}

void find_say(bool problem, const char *fmt, ...)
{
	char s[400];
	va_list ap;

	va_start(ap, fmt);
	(void)vsnprintf(s, sizeof(s), fmt, ap);
	va_end(ap);
	*(problem ? n_problems : n_hints) += 1U;
	if (emit) {
		out("{\"ev\":\"finding\",\"level\":\"%s\",\"s\":%s}", problem ? "problem" : "hint",
		    out_q(s));
	}
}

void find_begin(bool with_output, unsigned int *problems, unsigned int *hints)
{
	memset(bucket, 0, sizeof(bucket));
	emit = with_output;
	n_problems = problems;
	n_hints = hints;
}

void find_end(void)
{
	const char *one = "node", *many = "nodes";
#define N(r)  bucket[r].n, bucket[r].n == 1U ? one : many, bucket[r].names
	if (bucket[R_NO_WAY].n) {
		find_say(true, "%u %s without a way to the gateway (%s): no node that may route "
			"is within reach. Move them closer, put a node that may route in between, "
			"or add a gateway.", N(R_NO_WAY));
	}
	if (bucket[R_LOST].n) {
		find_say(true, "reports of %u %s were lost on the way (%s); from the worst only "
			"%ld %% arrived.", N(R_LOST), bucket[R_LOST].worst);
	}
	if (bucket[R_DROPPED].n) {
		find_say(true, "%u %s dropped messages they should have passed on (%s), up to %ld: "
			"too much goes through them. Fewer nodes behind one router, longer report "
			"periods, or another gateway.", N(R_DROPPED), bucket[R_DROPPED].worst);
	}
	if (bucket[R_FULL].n) {
		find_say(true, "%u %s could not hand over reports, up to %ld: their buffers were "
			"full. Their link takes messages more slowly than they come: a longer "
			"period, shorter messages, or a link with more slots.", N(R_FULL),
			bucket[R_FULL].worst);
	}
	if (bucket[R_GW_FULL].n) {
		find_say(false, "the gateway's radio had no room for messages to %u %s (%s): "
			"confirmed messages (QoS 1) wait there until the node has them, four at a "
			"time. Spread them over time or send them unconfirmed.", N(R_GW_FULL));
	}
	if (bucket[R_WEAK].n) {
		find_say(false, "%u %s with a link at the edge of their reach (%s), the weakest at "
			"%ld dBm: expect repeats, and losses when something moves. A node that may "
			"route nearer by gives a better parent.", N(R_WEAK), bucket[R_WEAK].worst);
	}
	if (bucket[R_RA].n) {
		find_say(false, "random access is crowded: %u %s got no answer to more than a "
			"fifth of their sends (%s), the worst to %ld %%. A slot for this kind of "
			"node (link=slot) keeps them apart.", N(R_RA), bucket[R_RA].worst);
	}
	if (bucket[R_TRIES].n) {
		find_say(false, "%u %s needing more than 1.5 transmissions per block (%s): a weak "
			"link or a busy channel.", N(R_TRIES));
	}
	if (bucket[R_BEHIND].n) {
		find_say(false, "%u %s carrying many others (%s), up to %ld: if such a router "
			"fails, all nodes behind it search a new way.", N(R_BEHIND),
			bucket[R_BEHIND].worst);
	}
	if (bucket[R_SLOW].n) {
		find_say(false, "reports of %u %s take longer than %u s (%s), up to %ld s.",
			bucket[R_SLOW].n, bucket[R_SLOW].n == 1U ? one : many, 10U,
			bucket[R_SLOW].names, bucket[R_SLOW].worst);
	}
	if (bucket[R_DL_SLOW].n) {
		find_say(false, "a message from the backend reaches %u %s that sleep only after up "
			"to %ld s (%s): they listen every few slots (airtime.battery.repetition, "
			".listen_every).", bucket[R_DL_SLOW].n, bucket[R_DL_SLOW].n == 1U ? one : many,
			bucket[R_DL_SLOW].worst, bucket[R_DL_SLOW].names);
	}
#undef N
}
