// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The engine's output: event lines collected until eng_out() takes them.
 * A line that does not fit is dropped whole and counted — a page that
 * runs long stretches without reading loses events, never half of one.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "eng_priv.h"
#include "sim_engine.h"

#define OUT_MAX (512U * 1024U)

static char buf[OUT_MAX];
static size_t len;
static uint32_t dropped;
static bool taken; /* eng_out() gave the text out: the next line starts anew */
static char quoted[4][260];
static unsigned int q_ix;

void out_reset(void)
{
	len = 0;
	dropped = 0;
	taken = false;
	buf[0] = '\0';
}

uint32_t out_dropped(void)
{
	return dropped;
}

void out(const char *fmt, ...)
{
	size_t room;
	va_list ap;
	int n;

	if (taken) {
		len = 0;
		taken = false;
	}
	room = sizeof(buf) - len;
	va_start(ap, fmt);
	n = vsnprintf(&buf[len], room, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n + 2U > room) {
		buf[len] = '\0';
		dropped++;
		return;
	}
	len += (size_t)n;
	buf[len++] = '\n';
	buf[len] = '\0';
}

/* Up to four strings per out() call; longer than 120 characters: cut. */
const char *out_q(const char *s)
{
	char *q = quoted[q_ix++ % 4U];
	size_t k = 0;

	q[k++] = '"';
	for (; *s != '\0' && k < 250U; s++) {
		unsigned char c = (unsigned char)*s;

		if (c == '"' || c == '\\') {
			q[k++] = '\\';
			q[k++] = (char)c;
		} else if (c >= 0x20U) {
			q[k++] = (char)c;
		}
	}
	q[k++] = '"';
	q[k] = '\0';
	return q;
}

const char *eng_out(void)
{
	if (taken) {
		len = 0; /* nothing new since the last call */
		buf[0] = '\0';
	}
	taken = true; /* the text stays until the next line is written */
	return buf;
}
