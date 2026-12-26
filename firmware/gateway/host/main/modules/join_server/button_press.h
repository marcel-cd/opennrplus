// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One press of the gateway's button, from its level read every
 * BUTTON_SAMPLE_US: let go before BUTTON_HOLD_US it was a short one,
 * still down then it is held. Plain C: no pin, no timer (join_button.c).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BUTTON_SAMPLE_US 50000
#define BUTTON_HOLD_US   3000000
/* Read as up this often in a row: let go, not a contact that bounces. */
#define BUTTON_UP_SAMPLES 2U

typedef enum {
	BUTTON_STILL, /* nothing new */
	BUTTON_SHORT, /* let go, and it was not held: the press is over */
	BUTTON_HELD,  /* held, once; it is still down */
	BUTTON_OVER,  /* let go after it was held: the press is over */
} button_news_t;

typedef struct {
	int64_t since_us;
	unsigned int up; /* samples in a row */
	bool held;       /* told */
} button_press_t;

/* The button went down at now_us. */
void button_press_begin(button_press_t *p, int64_t now_us);

/* Its level at now_us. After BUTTON_SHORT or BUTTON_OVER no more. */
button_news_t button_press_sample(button_press_t *p, bool down, int64_t now_us);
