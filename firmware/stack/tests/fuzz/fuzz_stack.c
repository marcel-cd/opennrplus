// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the whole receive path, with its state: a gateway's
 * radio (the sink), a router, a node at the gateway, a node behind the
 * router and a device that joins, in the stack's simulator (stack.h).
 * The input's first octet chooses the state the network is in — nobody
 * linked yet; the node in the middle of linking; node and router linked
 * and secured; the child linked to the router; an update on its way; the
 * gateway's broadcast window open —
 * then come frames (stack_frame.c), each handed to one node's radio as a
 * reception, with time moving between them.
 *
 * What must hold (stack_check.c): no report of the memory checks; a
 * frame without the network's keys changes no key, setting, route,
 * configuration data, update store or secured link, and brings nothing
 * to an app; a link's transmit counter never goes back; and when the
 * frames are over and none was a member's, the nodes that had their link
 * still get a message to the gateway and one back.
 */

#include <stdio.h>
#include <stdlib.h>

#include "fuzz_common.h"
#include "stack.h"

/* FUZZ_STACK_SHOW=1 in the environment: what the MACs log, with the
 * simulator's time — for looking into one input. */
static void show(void *user, int node, const char *fmt, va_list ap)
{
	(void)user;
	fprintf(stderr, "[%llu ms] node %d: ", (unsigned long long)(onrp_sim_now(&stack.w) / STACK_MS(1)),
		node);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size, 0};
	struct stack_frame f;
	enum stack_state s;
	uint32_t wait_ms;
	bool member = false;

	if (size < 1) {
		return -1;
	}
	s = (enum stack_state)(fuzz_u8(&in) % STACK_STATES);
	stack_restore(s);
	stack_seal_begin();
	if (getenv("FUZZ_STACK_SHOW") != NULL) {
		onrp_sim_log_set(&stack.w, show, NULL);
	}
	for (unsigned int n = 0; n < STACK_FRAMES_MAX && stack_frame_next(&in, &f, &wait_ms); n++) {
		onrp_sim_run_for(&stack.w, STACK_MS(wait_ms));
		(void)stack_radio_rx(&f, &member);
	}
	stack_check_end(stack_linked(s), member);
	return 0;
}

/* A state put back runs the same a second time — every transmission and
 * every event of the three seconds and of the messages at the end, by the
 * simulator's trace: nothing of a run stays outside what stack_restore()
 * copies. */
static void same_twice(void)
{
	uint32_t hash[2], count[2];

	for (int i = 0; i < 2; i++) {
		stack_restore(STACK_CHILD);
		onrp_sim_run_for(&stack.w, STACK_MS(3000));
		stack_check_end(stack_linked(STACK_CHILD), false);
		hash[i] = onrp_sim_trace_hash(&stack.w);
		count[i] = onrp_sim_trace_count(&stack.w);
	}
	FUZZ_CHECK(hash[0] == hash[1] && count[0] == count[1], "a state put back runs another way");
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc;
	(void)argv;
	stack_build();
	same_twice();
	if (fuzz_seeds_wanted()) {
		stack_seeds();
		fuzz_seeds_done();
	}
	return 0;
}
