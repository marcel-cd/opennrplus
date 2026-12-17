// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The channel model, in integers (0.5 dB steps), so a run gives the
 * same numbers on every machine:
 *
 *   path loss   PL(d) = PL(1 m) + 10 n log10(d / 1 m), or set per pair
 *   RSSI-2      TX power (PLCF code, Table 6.2.1-3a) - PL ± fading
 *   SNR         RSSI-2 - max(noise floor, strongest interferer)
 *   capture     a reception survives an overlapping transmission (or a
 *               background interferer) on its carrier only if it is at
 *               least capture_db above it; other carriers do not count
 *   thresholds  STF detection, header, payload per MCS (below; rough
 *               AWGN figures of the modulation and code rate — model
 *               choices, not from the standard)
 */

#include <stdbool.h>

#include <onrp/util.h>

#include "sim_priv.h"

#define POWER_NONE INT16_MIN

/* Thresholds, 0.25 dB steps. */
#define DETECT_SNR_Q2 (4 * 0)
#define HEADER_SNR_Q2 (4 * 1)
/* MCS0 BPSK 1/2, MCS1 QPSK 1/2, MCS2 QPSK 3/4, MCS3 16-QAM 1/2, MCS4
 * 16-QAM 3/4 (TS 103 636-3). */
static const int16_t payload_snr_q2[] = {4 * 0, 4 * 3, 4 * 6, 4 * 9, 4 * 12};

/* log2(x) in Q16 for x >= 1, integer only (bit-by-bit squaring). */
static int32_t log2_q16(uint32_t x)
{
	int32_t ip = 0;

	while ((x >> ip) > 1U) {
		ip++;
	}

	uint64_t z = ((uint64_t)x << 30) >> ip; /* [1, 2) in Q30 */
	int32_t r = ip << 16;

	for (int i = 15; i >= 0; i--) {
		z = (z * z) >> 30;
		if (z >= (2ULL << 30)) {
			z >>= 1;
			r |= 1 << i;
		}
	}
	return r;
}

static uint32_t isqrt64(uint64_t v)
{
	uint64_t r = 0;
	uint64_t bit = 1ULL << 62;

	while (bit > v) {
		bit >>= 2;
	}
	while (bit != 0) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
		bit >>= 2;
	}
	return (uint32_t)r;
}

int16_t onrp_sim_link_loss(const struct onrp_sim *w, int a, int b)
{
	if (w->loss_set[a][b]) {
		return w->loss_q1[a][b];
	}

	int64_t dx = (int64_t)w->node[a].x_mm - w->node[b].x_mm;
	int64_t dy = (int64_t)w->node[a].y_mm - w->node[b].y_mm;

	dx = ONRP_CLAMP(dx, -(int64_t)INT32_MAX, (int64_t)INT32_MAX);
	dy = ONRP_CLAMP(dy, -(int64_t)INT32_MAX, (int64_t)INT32_MAX);

	uint32_t d_mm = isqrt64((uint64_t)(dx * dx) + (uint64_t)(dy * dy));

	/* Closer than 1 m counts as 1 m. log10(d / 1 m) in Q16:
	 * log2(d_mm) * log10(2) - 3. */
	int64_t lg = ((int64_t)log2_q16(ONRP_MAX(d_mm, 1000U)) * 19728) >> 16;
	int64_t pl = w->cfg.pl0_db_q1 +
		     ((2 * (int64_t)w->cfg.pl_exp_x10 * (lg - 3 * 65536) + 32768) >> 16);

	return (int16_t)ONRP_MIN(pl, (int64_t)INT16_MAX - 1);
}

int16_t onrp_sim_rx_power_q1(const struct onrp_sim *w, int tx, int rx, int tx_power_dbm)
{
	int16_t loss = onrp_sim_link_loss(w, tx, rx);

	return loss == ONRP_SIM_LOSS_BLOCKED ? POWER_NONE : (int16_t)(2 * tx_power_dbm - loss);
}

int16_t sim_power_at_q1(const struct onrp_sim *w, const struct sim_tx *t, int r)
{
	int16_t loss = onrp_sim_link_loss(w, t->node, r);

	if (loss == ONRP_SIM_LOSS_BLOCKED) {
		return POWER_NONE;
	}

	int32_t p = t->power_q1 - loss;

	if (w->cfg.fading_db != 0) {
		/* Per transmission and receiver, from the seed. */
		uint64_t s = w->cfg.seed ^ ((uint64_t)t->id << 20) ^ (uint64_t)r;
		uint32_t span = 4U * w->cfg.fading_db + 1U;

		p += (int32_t)(sim_rand64(&s) % span) - 2 * w->cfg.fading_db;
	}
	return (int16_t)ONRP_CLAMP(p, INT16_MIN + 1, INT16_MAX);
}

void sim_quality(const struct onrp_sim *w, const struct sim_tx *t, int r, uint64_t t0,
		 uint64_t t1, struct sim_quality *q)
{
	int32_t p = sim_power_at_q1(w, t, r);
	int32_t worst = POWER_NONE;
	bool clean = p != POWER_NONE;

	for (int i = 0; i < SIM_MAX_TX; i++) {
		const struct sim_tx *u = &w->tx[i];

		if (u->id == 0 || u == t || u->carrier != t->carrier || u->start >= t1 ||
		    u->end <= t0) {
			continue;
		}
		if (u->node == r) {
			clean = false; /* half duplex: r sent during the reception */
			continue;
		}

		int32_t pi = sim_power_at_q1(w, u, r);

		if (pi == POWER_NONE) {
			continue;
		}
		worst = ONRP_MAX(worst, pi);
		if (p - pi < w->cfg.capture_db_q1) {
			clean = false;
		}
	}

	int32_t bg = sim_interf_q1(w, t->carrier, t0, t1);

	if (bg != POWER_NONE) {
		worst = ONRP_MAX(worst, bg);
		if (p - bg < w->cfg.capture_db_q1) {
			clean = false;
		}
	}

	int32_t floor = ONRP_MAX((int32_t)w->cfg.noise_dbm_q1, worst);

	q->rssi_q1 = (int16_t)p;
	q->snr_q2 = (int16_t)ONRP_CLAMP(2 * (p - floor), INT16_MIN + 1, INT16_MAX);
	q->clean = clean;
}

int16_t sim_energy_q1(const struct onrp_sim *w, int r, uint16_t carrier, uint64_t t0,
		      uint64_t t1)
{
	int32_t e = ONRP_MAX((int32_t)w->cfg.noise_dbm_q1,
			     (int32_t)sim_interf_q1(w, carrier, t0, t1));

	for (int i = 0; i < SIM_MAX_TX; i++) {
		const struct sim_tx *u = &w->tx[i];

		if (u->id == 0 || u->node == r || u->carrier != carrier || u->start >= t1 ||
		    u->end <= t0) {
			continue;
		}
		e = ONRP_MAX(e, (int32_t)sim_power_at_q1(w, u, r));
	}
	return (int16_t)e;
}

bool sim_detectable(int16_t snr_q2)
{
	return snr_q2 >= DETECT_SNR_Q2;
}

bool sim_header_ok(const struct sim_quality *q)
{
	return q->clean && q->snr_q2 >= HEADER_SNR_Q2;
}

bool sim_payload_ok(const struct sim_quality *q, uint8_t mcs)
{
	return q->clean && mcs < ONRP_ARRAY_SIZE(payload_snr_q2) &&
	       q->snr_q2 >= payload_snr_q2[mcs];
}
