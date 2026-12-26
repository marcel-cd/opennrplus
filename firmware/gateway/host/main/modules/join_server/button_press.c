// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* button_press — see button_press.h. */

#include "button_press.h"

void button_press_begin(button_press_t *p, int64_t now_us)
{
	*p = (button_press_t){.since_us = now_us};
}

button_news_t button_press_sample(button_press_t *p, bool down, int64_t now_us)
{
	if (!down) {
		p->up++;
		if (p->up < BUTTON_UP_SAMPLES) {
			return BUTTON_STILL;
		}
		return p->held ? BUTTON_OVER : BUTTON_SHORT;
	}
	p->up = 0U;
	if (!p->held && now_us - p->since_us >= BUTTON_HOLD_US) {
		p->held = true;
		return BUTTON_HELD;
	}
	return BUTTON_STILL;
}
