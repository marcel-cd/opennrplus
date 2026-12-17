// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Channels: which carriers to scan / search, how a measured frame is
 * classified and which channel an FT picks — TS 103 636-4 5.1.2 with
 * the band 1 values of 7.2. Pure functions.
 */

#include <onrp/phy.h>
#include <onrp/util.h>

#include "core_priv.h"

/* The band a scan covers: band 1 ("radio.channel 0 = scan band 1",
 * doc/stack/mac.org), else the band of the configured carrier, else the
 * first one the radio reports (impl.). */
static const struct onrp_phy_band *scan_band(const struct onrp_phy_caps *c, uint16_t carrier)
{
	const struct onrp_phy_band *of_carrier = NULL;

	for (int i = 0; i < c->band_count && i < ONRP_PHY_CAPS_BANDS; i++) {
		const struct onrp_phy_band *b = &c->band[i];

		if (b->number == 1) {
			return b;
		}
		if (carrier >= b->carrier_min && carrier <= b->carrier_max) {
			of_carrier = b;
		}
	}
	return of_carrier != NULL ? of_carrier : (c->band_count > 0 ? &c->band[0] : NULL);
}

int mac_chan_candidates(const struct onrp_phy_caps *caps, uint16_t fallback, uint32_t first,
			uint16_t *out, int max)
{
	const struct onrp_phy_band *b = scan_band(caps, fallback);
	int n = 0;

	if (b == NULL || b->carrier_max < b->carrier_min || max <= 0) {
		if (max > 0) {
			out[0] = fallback;
		}
		return max > 0 ? 1 : 0;
	}
	/* 1.728 MHz channels on band 1: the carriers 1657..1677 sit on a
	 * 0.864 MHz raster and neighbouring channels must be >= 1.728 MHz
	 * apart (TS 103 636-2 5.4.1, 5.4.2, Table 5.4.2-1), so every second
	 * carrier from the lowest (1657, 1659, … 1677) is the set without
	 * overlap. Starting at the lowest is the impl. choice. */
	for (uint32_t c = b->carrier_min; c <= b->carrier_max && n < max; c += 2U) {
		n++;
	}
	/* Rotate by `first`: the order is free (5.1.2 step 1); a random
	 * start spreads FTs over equally quiet channels (impl.). */
	for (int i = 0; i < n; i++) {
		out[i] = (uint16_t)(b->carrier_min + 2U * (((uint32_t)i + first) % (uint32_t)n));
	}
	return n;
}

int8_t mac_chan_thr_max(const struct onrp_phy_caps *caps, uint16_t carrier)
{
	const struct onrp_phy_band *b = scan_band(caps, carrier);
	int tx_max = b != NULL ? b->tx_power_max_dbm : 23;
	/* RSSI_THRESHOLD_MAX, band 1: "-52 dBm - MAX TX power of the RD"
	 * (TS 103 636-4 7.2, bands 1/2/9/22/23; the max TX power from the
	 * power class, TS 103 636-2 Table 6.2.1-1): class I (23 dBm) gives
	 * -75 dBm. Never below the free threshold. */
	int thr = -52 - tx_max;

	return (int8_t)ONRP_MAX(thr, MAC_RSSI_THRESHOLD_MIN_DBM);
}

void mac_chan_classify(struct onrp_mac_chan *ch, const int8_t *v, int n, int8_t thr_max)
{
	for (int i = 0; i < n; i++) {
		int8_t x = v[i];

		/* 5.1.2 step 3: by the subslot's highest RSSI-1. A subslot
		 * without a measurement has no valid status and saturation
		 * (> 0) is very strong: both count as busy (impl.). */
		if (x == ONRP_PHY_RSSI_NOT_MEASURED || x > 0) {
			ch->busy++;
			ch->max_dbm = 1; /* > 0: the loudest there is */
			continue;
		}
		if (x <= MAC_RSSI_THRESHOLD_MIN_DBM) {
			ch->free++;
		} else if (x <= thr_max) {
			ch->possible++;
		} else {
			ch->busy++;
		}
		if (x > ch->max_dbm) {
			ch->max_dbm = x;
		}
	}
}

static bool all_free(const struct onrp_mac_chan *c)
{
	return c->busy == 0 && c->possible == 0;
}

bool mac_chan_better(const struct onrp_mac_chan *a, const struct onrp_mac_chan *b)
{
	/* 5.1.2 step 5: every subslot free first, else fewest busy, then
	 * fewest possible. */
	if (all_free(a) != all_free(b)) {
		return all_free(a);
	}
	if (a->busy != b->busy) {
		return a->busy < b->busy;
	}
	return a->possible < b->possible;
}

/* a picked before b: mac_chan_better(), then the quieter one (impl.). */
static bool better(const struct onrp_mac_chan *a, const struct onrp_mac_chan *b)
{
	if (mac_chan_better(a, b) || mac_chan_better(b, a)) {
		return mac_chan_better(a, b);
	}
	return a->max_dbm < b->max_dbm;
}

int mac_chan_select(const struct onrp_mac_chan *ch, int n)
{
	int best = -1;

	for (int i = 0; i < n; i++) {
		if (ch[i].done && (best < 0 || better(&ch[i], &ch[best]))) {
			best = i;
		}
	}
	return best;
}
