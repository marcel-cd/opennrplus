// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC security mode 1 counters per link — TS 103 636-4 cl. 5.9.1.1
 * (uniqueness, random start), 5.9.1.3 (HPC + 1 when the sequence
 * number is 0 / rolls over 0), Table 6.4.3.1-2 (resynchronisation).
 * Per link and set by unicast only (S1). The counter never wraps: what
 * happens at HPC 0xFFFFFFFF and at HPC 0 is in onrp/mac/sec.h, "The ends
 * of the counter".
 */

#include <errno.h>

#include <onrp/mac/sec.h>

enum {
	RX_NONE = 0,  /* no HPC known */
	RX_KNOWN = 1, /* HPC known (we sent a resync), no PDU yet */
	RX_SYNCED = 2,
};

#define SN_MOD 4096U

/* At its end: the last HPC, and the next PDU's SN 0 asks for one more. */
static void spend(struct onrp_sec_tx_ctr *c)
{
	c->hpc = ONRP_SEC_HPC_LAST;
	c->next_sn = 0;
}

bool onrp_sec_tx_spent(const struct onrp_sec_tx_ctr *c)
{
	return c->hpc == ONRP_SEC_HPC_LAST && c->next_sn == 0;
}

void onrp_sec_tx_init(struct onrp_sec_tx_ctr *c, uint32_t hpc_random, uint16_t first_sn)
{
	/* The lower half of the range: the end is 2^31 HPCs away, one less
	 * for the first PDU's HPC where the first SN is 0 (sec.h). */
	c->hpc = hpc_random & ONRP_SEC_HPC_FIRST_MAX;
	c->next_sn = first_sn & ONRP_MAC_SN_MAX;
}

int onrp_sec_tx_next(struct onrp_sec_tx_ctr *c, uint16_t *sn, uint32_t *hpc)
{
	uint16_t s = c->next_sn;

	if (onrp_sec_tx_spent(c)) {
		return -EOVERFLOW; /* cl. 5.9.1.1: never a value again */
	}
	c->next_sn = (uint16_t)((s + 1U) & ONRP_MAC_SN_MAX);
	/* cl. 5.9.1.3: "if the MAC PDU sequence number is 0 or rolls over
	 * 0 ...: increment the HPC by one". */
	if (s == 0) {
		c->hpc++;
	}
	*sn = s;
	*hpc = c->hpc;
	return 0;
}

uint32_t onrp_sec_tx_bump_hpc(struct onrp_sec_tx_ctr *c)
{
	/* cl. 5.9.1.3: "increase the HPC at least by one from the
	 * previously used value". None above the last: the end. */
	if (c->hpc == ONRP_SEC_HPC_LAST) {
		spend(c);
	} else {
		c->hpc++;
	}
	return c->hpc;
}

int onrp_sec_tx_adopt(struct onrp_sec_tx_ctr *c, uint32_t hpc)
{
	/* Keeping next_sn, (hpc, SN) pairs from here on are unused as long
	 * as hpc is not below ours (impl.). */
	if (hpc < c->hpc) {
		return -EALREADY;
	}
	c->hpc = hpc;
	return 0;
}

void onrp_sec_tx_leap(struct onrp_sec_tx_ctr *c, const struct onrp_sec_rx_ctr *rx)
{
	if (rx->state != RX_NONE && rx->hpc > c->hpc) {
		c->hpc = rx->hpc;
	}
	if (c->hpc > ONRP_SEC_HPC_LAST - (ONRP_SEC_HPC_STEP + 1U)) {
		spend(c); /* no room for the leap: a new counter (sec.h) */
		return;
	}
	c->hpc += ONRP_SEC_HPC_STEP + 1U;
}

void onrp_sec_rx_init(struct onrp_sec_rx_ctr *c)
{
	c->hpc = 0;
	c->psn = 0;
	c->window = 0;
	c->state = RX_NONE;
}

void onrp_sec_rx_expect(struct onrp_sec_rx_ctr *c, uint32_t hpc)
{
	c->hpc = hpc;
	c->psn = 0;
	c->window = 0;
	c->state = RX_KNOWN;
}

void onrp_sec_rx_sync(struct onrp_sec_rx_ctr *c, uint32_t hpc, uint16_t psn)
{
	c->hpc = hpc;
	c->psn = psn & ONRP_MAC_SN_MAX;
	c->window = 1;
	c->state = RX_SYNCED;
}

/* The HPC of a PDU on the link's counter: the one after `from` when the
 * sequence number wrapped. Past the last one there is none: the sender
 * stops there (onrp_sec_tx_next()), so this is no PDU of the link. HPC 0
 * in its place would lie below the highest received, where
 * onrp_sec_rx_accept() records nothing: the same PDU would open twice. */
static int hpc_next(uint32_t from, bool wrapped, uint32_t *hpc)
{
	if (wrapped && from == ONRP_SEC_HPC_LAST) {
		return -EALREADY;
	}
	*hpc = from + (wrapped ? 1U : 0U);
	return 0;
}

int onrp_sec_rx_hpc(const struct onrp_sec_rx_ctr *c, uint16_t psn, uint32_t *hpc)
{
	uint16_t diff, back;

	psn &= ONRP_MAC_SN_MAX;
	switch (c->state) {
	case RX_KNOWN:
		/* No previous PSN: the in-order rule's "is 0" part. */
		return hpc_next(c->hpc, psn == 0, hpc);
	case RX_SYNCED:
		break;
	default:
		return -ENOENT;
	}
	diff = (uint16_t)((psn - c->psn) & ONRP_MAC_SN_MAX);
	if (diff == 0) {
		return -EALREADY; /* the highest PDU again */
	}
	if (diff < SN_MOD / 2) {
		/* Ahead: wrapped past 0 → next HPC (cl. 5.9.1.3). */
		return hpc_next(c->hpc, psn < c->psn, hpc);
	}
	/* Behind (reordered by parallel HARQ processes): inside the window
	 * and not seen yet (impl.). */
	back = (uint16_t)(SN_MOD - diff);
	if (back >= ONRP_SEC_RX_WINDOW || ((c->window >> back) & 1U) != 0) {
		return -EALREADY;
	}
	if (psn > c->psn && c->hpc == 0) {
		return -EALREADY; /* before the sequence number's wrap: no HPC below 0 */
	}
	*hpc = c->hpc - (psn > c->psn ? 1U : 0U);
	return 0;
}

int onrp_sec_rx_check(const struct onrp_sec_rx_ctr *c, uint32_t hpc, uint16_t psn)
{
	uint64_t cand = ((uint64_t)hpc << 12) | (psn & ONRP_MAC_SN_MAX);
	uint64_t high = ((uint64_t)c->hpc << 12) | c->psn;

	switch (c->state) {
	case RX_KNOWN:
		return cand >= ((uint64_t)c->hpc << 12) ? 0 : -EALREADY;
	case RX_SYNCED:
		break;
	default:
		return 0;
	}
	if (cand > high) {
		return 0;
	}
	/* Behind: inside the window and not seen yet (impl., as rx_hpc). */
	if (high - cand >= ONRP_SEC_RX_WINDOW || ((c->window >> (high - cand)) & 1U) != 0) {
		return -EALREADY;
	}
	return 0;
}

int onrp_sec_link_check(const struct onrp_sec_rx_ctr *rx, const struct onrp_sec_tx_ctr *tx,
			uint32_t hpc, uint16_t psn)
{
	int err = onrp_sec_rx_check(rx, hpc, psn);

	if (err != 0) {
		return err;
	}
	/* One back: the reorder window across a wrap of the sequence
	 * number. In 64 bits: the HPC's range has two ends, above the last
	 * HPC there is nothing. */
	if (rx->state != RX_NONE && (uint64_t)hpc + 1U >= rx->hpc &&
	    hpc <= (uint64_t)rx->hpc + ONRP_SEC_HPC_STEP) {
		return 0;
	}
	return hpc >= tx->hpc && hpc <= (uint64_t)tx->hpc + ONRP_SEC_HPC_STEP ? 0 : -ERANGE;
}

void onrp_sec_rx_accept(struct onrp_sec_rx_ctr *c, uint32_t hpc, uint16_t psn)
{
	uint64_t cand = ((uint64_t)hpc << 12) | (psn & ONRP_MAC_SN_MAX);
	uint64_t high = ((uint64_t)c->hpc << 12) | c->psn;

	if (c->state != RX_SYNCED) {
		onrp_sec_rx_sync(c, hpc, psn);
		return;
	}
	if (cand > high) {
		uint64_t shift = cand - high;

		c->window = shift >= ONRP_SEC_RX_WINDOW ? 0 : c->window << shift;
		c->window |= 1U;
		c->hpc = hpc;
		c->psn = psn & ONRP_MAC_SN_MAX;
	} else if (high - cand < ONRP_SEC_RX_WINDOW) {
		c->window |= 1U << (high - cand);
	}
}
