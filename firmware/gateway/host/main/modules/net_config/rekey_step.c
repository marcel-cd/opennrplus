// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A key change's phases — see rekey_step.h. */

#include "rekey_step.h"

#define KEY_NONE 0xFFu

bool rekey_node_done(rekey_phase_t phase, uint8_t holds, uint8_t seals, uint8_t seal)
{
	return phase == REKEY_HANDING_OUT ? holds == rekey_next(seal)
					  : holds == seal && seals == seal;
}

rekey_wait_t rekey_stands(bool may_send, uint32_t followers, uint32_t followers_away, bool all_done)
{
	return !may_send && (followers != 0u || !all_done) ? REKEY_WAIT_CLOUD
	       : followers != 0u && followers_away != 0u   ? REKEY_WAIT_FOLLOWERS
							   : REKEY_GO;
}

void rekey_clock_start(rekey_clock_t *c)
{
	*c = (rekey_clock_t){0};
}

uint32_t rekey_clock_tick(rekey_clock_t *c, int64_t now_us, bool runs)
{
	if (runs && c->ran) {
		c->ran_us += now_us - c->at_us;
	}
	c->at_us = now_us;
	c->ran = runs;
	return (uint32_t)(c->ran_us / 1000000);
}

rekey_step_t rekey_step(rekey_phase_t phase, bool runs, uint32_t ran_s, bool all_done,
			uint32_t switch_s, uint32_t grace_s)
{
	if (!runs) {
		return REKEY_STAY;
	}
	if (phase == REKEY_HANDING_OUT && (all_done || ran_s >= switch_s)) {
		return REKEY_SWITCH;
	}
	if (phase == REKEY_GRACE && ran_s >= grace_s) {
		return REKEY_DONE;
	}
	return REKEY_STAY;
}

rekey_wait_t rekey_waits(bool may_send, uint32_t followers, uint32_t followers_away,
			 bool changing)
{
	return !may_send                                ? REKEY_WAIT_CLOUD
	       : followers != 0u && followers_away != 0u ? REKEY_WAIT_FOLLOWERS
	       : changing                               ? REKEY_WAIT_SWITCH
							: REKEY_GO;
}

const char *rekey_waits_str(rekey_wait_t w)
{
	return w == REKEY_WAIT_CLOUD	   ? "the gateway has no connection to its cloud"
	       : w == REKEY_WAIT_FOLLOWERS ? "a gateway that follows this one is away"
	       : w == REKEY_WAIT_SWITCH	   ? "nodes still change over from the last key change"
					   : "it starts in a moment";
}

uint8_t rekey_next(uint8_t seal)
{
	return (uint8_t)((seal + 1u) & 3u);
}

rekey_phase_t rekey_phase_of(uint8_t seal, uint8_t other)
{
	if (other == KEY_NONE || other > 3u || other == seal) {
		return REKEY_NONE;
	}
	return other == rekey_next(seal) ? REKEY_HANDING_OUT : REKEY_GRACE;
}
