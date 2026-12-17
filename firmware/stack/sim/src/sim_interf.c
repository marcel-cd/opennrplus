// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Background interferers: something on a carrier that is not one of the
 * simulated radios (another system, a busy DECT channel), at the same
 * level at every node, on continuously or in periodic bursts. RSSI-1,
 * LBT and receptions on that carrier see it (sim_channel.c); other
 * carriers do not.
 */

#include <errno.h>

#include <onrp/util.h>

#include "sim_priv.h"

int onrp_sim_interferer_add(struct onrp_sim *w, const struct onrp_sim_interferer *i)
{
	if (i == NULL || (i->period != 0 && (i->on == 0 || i->on > i->period))) {
		return -EINVAL;
	}
	if (w->n_interf >= SIM_MAX_INTERF) {
		return -ENOMEM;
	}
	w->interf[w->n_interf] = *i;
	return w->n_interf++;
}

void onrp_sim_interferers_clear(struct onrp_sim *w)
{
	w->n_interf = 0;
}

/* Interferer i is on somewhere in [t0, t1). */
static bool on_during(const struct onrp_sim_interferer *i, uint64_t t0, uint64_t t1)
{
	if (i->period == 0) {
		return true;
	}

	uint64_t p = i->period;
	/* Where t0 falls in the cycle that starts at phase (mod p). */
	uint64_t pos = (t0 + p - i->phase % p) % p;

	if (pos < i->on) {
		return true;
	}
	/* The next on-time starts p - pos later. */
	return t0 + (p - pos) < t1;
}

int16_t sim_interf_q1(const struct onrp_sim *w, uint16_t carrier, uint64_t t0, uint64_t t1)
{
	int16_t best = INT16_MIN;

	for (int k = 0; k < w->n_interf; k++) {
		const struct onrp_sim_interferer *i = &w->interf[k];

		if (i->carrier == carrier && on_during(i, t0, t1)) {
			best = ONRP_MAX(best, i->power_q1);
		}
	}
	return best;
}
