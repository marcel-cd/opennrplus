// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: link adaptation (plan 4.6) — the MCS of a link's data, each
 * end for what it sends, between the signalling MCS (MAC_SIG_MCS: beacons
 * and association, which every node must hear) and radio.mcs (the build's:
 * the buffers and the longest part are sized for it).
 *
 *  - What the standard gives: every HARQ feedback carries a Channel Quality
 *    Indicator, "the index [selected] in such a manner that the BLER does
 *    not exceed 10 % with the indicated MCS" (TS 103 636-4 6.2.2, Table
 *    6.2.2-3). The receiver of a link reports it from the signal of what
 *    it received; the sender follows it. Nothing else is sent.
 *  - The report: the peer's SNR here, smoothed over its packets (a quarter
 *    of each new one), less LA_MARGIN, against the SNR each MCS needs
 *    (la_need: impl., QPSK 1/2 .. 16-QAM 3/4 over AWGN; to be replaced by
 *    the bench's figures, plan 8.5).
 *  - Without a report yet (the first block; a link by random access, whose
 *    answers carry no HARQ feedback): the same estimate from the peer's
 *    signal here, one MCS lower — both ends send with one power.
 *  - Down at once: when the report says so, and one MCS for every block
 *    that needed a retransmission or was given up. Up: straight to the
 *    estimate while no block ever failed on the link; after a failure one
 *    MCS at a time, after LA_UP_AFTER blocks delivered at their first
 *    transmission and not within LA_HOLD blocks of the failure.
 *  - The floor: the signalling MCS, or — with short parts — the lowest
 *    MCS at which a block still carries LA_ROOM_MIN octets of SDU.
 *  - A block keeps the MCS it was built with through its retransmissions
 *    (5.5.1: the same transport block). An SDU sized for a higher MCS than
 *    the link has now goes out with the lowest that still carries it
 *    (mac_la_fit()); if that fails, the layer above forms it again for the
 *    room there is.
 *
 * Plain logic, no radio: tests/sim/src/test_la.c.
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define LA_MARGIN_Q2 (4 * 3) /* dB below the measured SNR that must still do */
#define LA_UP_AFTER  2U
#define LA_HOLD      16U
#define LA_MCS_MAX   4U
#define LA_ROOM_MIN  32U /* octets of SDU a data block must carry at least */

/* SNR (0.25 dB) for a block error rate of 10 %, MCS0..4 (TS 103 636-3:
 * BPSK 1/2, QPSK 1/2, QPSK 3/4, 16-QAM 1/2, 16-QAM 3/4). */
static const int16_t la_need_q2[LA_MCS_MAX + 1U] = {4 * 0, 4 * 3, 4 * 6, 4 * 9, 4 * 12};

void mac_la_reset(struct onrp_mac_la *la, uint8_t mcs)
{
	*la = (struct onrp_mac_la){.mcs = mcs};
}

void mac_la_heard(struct onrp_mac_la *la, int16_t snr_q2)
{
	if (!la->heard) {
		la->heard = true;
		la->snr_q2 = snr_q2;
		return;
	}
	la->snr_q2 = (int16_t)(la->snr_q2 + (snr_q2 - la->snr_q2) / 4);
}

/* The highest MCS the smoothed signal carries with the margin; -1: none. */
static int carried(const struct onrp_mac_la *la)
{
	int m = -1;

	for (unsigned int i = 0; i <= LA_MCS_MAX; i++) {
		if (la->snr_q2 - LA_MARGIN_Q2 >= la_need_q2[i]) {
			m = (int)i;
		}
	}
	return m;
}

uint8_t mac_la_cqi(const struct onrp_mac_la *la)
{
	/* Table 6.2.2-3: 0000 out of range, 0001 MCS-0, 0010 MCS-1, ... What
	 * we decoded is in range: MCS-0 at least. Nothing heard: no report. */
	return !la->heard ? 0U : (uint8_t)(ONRP_MAX(carried(la), 0) + 1);
}

void mac_la_fb(struct onrp_mac_la *la, uint8_t cqi)
{
	if (cqi != 0U && cqi <= 12U) {
		la->peer_cqi = cqi;
	}
}

void mac_la_result(struct onrp_mac_la *la, bool first_try)
{
	if (first_try) {
		la->good += la->good < UINT8_MAX ? 1U : 0U;
		la->hold -= la->hold > 0U ? 1U : 0U;
		return;
	}
	la->good = 0;
	la->burnt = true;
	la->hold = LA_HOLD;
	la->mcs -= la->mcs > 0U ? 1U : 0U; /* the floor: mac_la_pick() */
}

/* The MCS the next new block gets, and whether that is a step. */
static uint8_t next(const struct onrp_mac_la *la, uint8_t floor, uint8_t ceil, bool *step)
{
	int want = la->peer_cqi != 0U ? (int)la->peer_cqi - 1
		   : la->heard	      ? carried(la) - 1
				      : (int)floor;
	uint8_t target = (uint8_t)ONRP_CLAMP(want, (int)floor, (int)ceil);
	uint8_t mcs = (uint8_t)ONRP_CLAMP((int)la->mcs, (int)floor, (int)ceil);

	*step = false;
	if (target < mcs) {
		*step = true;
		return target;
	}
	/* Up: to the estimate at once while nothing ever failed here, else
	 * one MCS after LA_UP_AFTER good blocks and the hold. */
	if (target > mcs && !la->burnt) {
		*step = true;
		return target;
	}
	if (target > mcs && la->hold == 0U && la->good >= LA_UP_AFTER) {
		*step = true;
		return (uint8_t)(mcs + 1U);
	}
	return mcs;
}

uint8_t mac_la_peek(const struct onrp_mac_la *la, uint8_t floor, uint8_t ceil)
{
	bool step;

	return next(la, floor, ceil, &step);
}

uint8_t mac_la_pick(struct onrp_mac_la *la, uint8_t floor, uint8_t ceil)
{
	bool step;

	la->mcs = next(la, floor, ceil, &step);
	if (step) {
		la->good = 0;
	}
	return la->mcs;
}

uint8_t mac_la_floor(const struct onrp_mac *mac, bool t2, uint8_t subslots, uint8_t ceil)
{
	/* Never below the MCS at which the part still carries a segment of
	 * the layer above (its headers and some payload): with the shortest
	 * parts the signalling MCS leaves no room for one. */
	for (uint8_t m = mac_sig_mcs(mac); m < ceil; m++) {
		if (mac_dpdu_room(mac, m, MAC_DH_DATA, t2, subslots) >= (int)LA_ROOM_MIN) {
			return m;
		}
	}
	return (uint8_t)ONRP_MAX(ceil, mac_sig_mcs(mac));
}

uint8_t mac_la_fit(const struct onrp_mac *mac, uint8_t mcs, uint8_t hdr, bool t2, uint8_t subslots,
		   size_t len)
{
	for (uint8_t m = mcs; m <= mac->par.mcs; m++) {
		if ((size_t)mac_dpdu_room(mac, m, hdr, t2, subslots) >= len) {
			return m;
		}
	}
	return mcs;
}
