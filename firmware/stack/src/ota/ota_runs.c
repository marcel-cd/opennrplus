// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The update entity, PT: what of the file it holds — [0, got) and up to
 * ONRP_OTA_RUNS ranges beyond it, sorted, apart from each other and from
 * got (doc/stack/update.org, "Several children at once": a pass brings
 * blocks at any offset, a lost one leaves a gap). Plain sets of octets;
 * the store is written by ota_pull.c, each octet once.
 */

#include <onrp/util.h>

#include "ota_priv.h"

uint32_t ota_runs_held(const struct onrp_ota_pull *p)
{
	uint32_t n = p->got;

	for (uint8_t i = 0; i < p->n_run; i++) {
		n += p->run[i].b - p->run[i].a;
	}
	return n;
}

uint32_t ota_runs_skip(const struct onrp_ota_pull *p, uint32_t off)
{
	if (off < p->got) {
		return p->got;
	}
	for (uint8_t i = 0; i < p->n_run; i++) {
		if (off >= p->run[i].a && off < p->run[i].b) {
			return p->run[i].b;
		}
	}
	return off;
}

int ota_runs_new(const struct onrp_ota_pull *p, uint32_t a, uint32_t b, struct onrp_ota_run *out,
		 int max)
{
	int n = 0;

	a = ONRP_MAX(a, p->got);
	for (uint8_t i = 0; i <= p->n_run && a < b; i++) {
		/* The gap before run i (after the last: to b). */
		uint32_t end = i < p->n_run ? ONRP_MIN(b, p->run[i].a) : b;

		if (a < end) {
			if (n == max) {
				return -1;
			}
			out[n++] = (struct onrp_ota_run){.a = a, .b = end};
		}
		if (i < p->n_run) {
			a = ONRP_MAX(a, p->run[i].b);
		}
	}
	return n;
}

bool ota_runs_fits(const struct onrp_ota_pull *p, uint32_t a, uint32_t b)
{
	if (a <= p->got || p->n_run < ONRP_OTA_RUNS) {
		return true;
	}
	/* The list is full: only a range that reaches one it holds is kept. */
	for (uint8_t i = 0; i < p->n_run; i++) {
		if (a <= p->run[i].b && b >= p->run[i].a) {
			return true;
		}
	}
	return false;
}

void ota_runs_add(struct onrp_ota_pull *p, uint32_t a, uint32_t b)
{
	uint8_t i = 0, k;

	if (a <= p->got) {
		p->got = ONRP_MAX(p->got, b);
	} else {
		while (i < p->n_run && p->run[i].b < a) {
			i++; /* the runs before it, apart */
		}
		if (i < p->n_run && p->run[i].a <= b) {
			p->run[i].a = ONRP_MIN(p->run[i].a, a); /* it reaches run i */
			p->run[i].b = ONRP_MAX(p->run[i].b, b);
		} else if (p->n_run < ONRP_OTA_RUNS) {
			for (k = p->n_run; k > i; k--) {
				p->run[k] = p->run[k - 1U];
			}
			p->run[i] = (struct onrp_ota_run){.a = a, .b = b};
			p->n_run++;
		} else {
			return; /* no room (ota_runs_fits() said so) */
		}
	}
	/* Runs that now touch got, or the one grown, join. */
	i = 0;
	while (i < p->n_run && p->run[i].a <= p->got) {
		p->got = ONRP_MAX(p->got, p->run[i].b);
		i++;
	}
	if (i != 0U) {
		for (k = 0; k + i < p->n_run; k++) {
			p->run[k] = p->run[k + i];
		}
		p->n_run = (uint8_t)(p->n_run - i);
	}
	for (k = 0; k + 1U < p->n_run;) {
		if (p->run[k].b >= p->run[k + 1U].a) {
			p->run[k].b = ONRP_MAX(p->run[k].b, p->run[k + 1U].b);
			for (uint8_t j = (uint8_t)(k + 1U); j + 1U < p->n_run; j++) {
				p->run[j] = p->run[j + 1U];
			}
			p->n_run--;
		} else {
			k++;
		}
	}
}
