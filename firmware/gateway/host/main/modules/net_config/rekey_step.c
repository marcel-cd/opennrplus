// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A key change's phases — see rekey_step.h. */

#include "rekey_step.h"

#define KEY_NONE 0xFFu

rekey_step_t rekey_step(rekey_phase_t phase, uint32_t age_s, bool all_hold, uint32_t switch_s,
			uint32_t grace_s)
{
	if (phase == REKEY_HANDING_OUT && (all_hold || age_s >= switch_s)) {
		return REKEY_SWITCH;
	}
	if (phase == REKEY_GRACE && age_s >= grace_s) {
		return REKEY_DONE;
	}
	return REKEY_STAY;
}

bool rekey_may_start(uint32_t followers, uint32_t followers_away, bool session)
{
	return followers == 0u || (followers_away == 0u && session);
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
