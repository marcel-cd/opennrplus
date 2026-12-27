// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random steps on a link's counters (src/mac/sec/sec_ctr.c; TS 103 636-4
 * 5.9.1.1, 5.9.1.3; rule S1), for fuzz_mac_sec.c: received PDUs, our own
 * sends, resynchronisation, a new association — begun in the middle of
 * the HPC's range or at one of its two ends. What must hold, at the ends
 * too: the transmit counter never goes back and every PDU's (HPC, SN) is
 * above the one before, until the counter stops at HPC 0xFFFFFFFF; the
 * highest received (HPC, PSN) never goes back by a received PDU; a PDU
 * taken once is refused the second time; no HPC is taken or given round
 * the end.
 */

#include <errno.h>

#include <onrp/mac/sec.h>

#include "fuzz_common.h"
#include "mac_sec.h"

/* (HPC, PSN) as one number: what "newer" means (sec_ctr.c). */
static uint64_t at(uint32_t hpc, uint16_t psn)
{
	return ((uint64_t)hpc << 12) | (psn & ONRP_MAC_SN_MAX);
}

/* Where the steps begin, by the input's first two octets: in the lower
 * half of the range, where a link's counter is drawn; within 1024 HPCs of
 * HPC 0; or within 1024 of HPC 0xFFFFFFFF, the last one. The counter has
 * two ends and wraps at neither (onrp/mac/sec.h): the steps go up to
 * them and past, and every check below counts in 64 bits. */
#define HPC_START 0x00100000U

static uint32_t start_hpc(uint16_t v)
{
	switch (v >> 14) {
	case 2:
		return v & 0x3FFU;
	case 3:
		return ONRP_SEC_HPC_LAST - (v & 0x3FFU);
	default:
		return HPC_START + v;
	}
}

/* An HPC a few beside hpc: round the end too, as a stranger may send it. */
static uint32_t near(uint32_t hpc, uint8_t by)
{
	return hpc + by - 4U;
}

static struct onrp_sec_rx_ctr rx;
static struct onrp_sec_tx_ctr tx;
static uint64_t sent; /* 1 + the last PDU's (HPC, SN); 0: none yet */

/* Our next PDU: above every one before, or none at the counter's end. */
static void send_next(void)
{
	const struct onrp_sec_tx_ctr tx0 = tx;
	uint32_t hpc;
	uint16_t sn;

	if (onrp_sec_tx_next(&tx, &sn, &hpc) != 0) {
		FUZZ_CHECK(onrp_sec_tx_spent(&tx) && tx.hpc == tx0.hpc && tx.next_sn == tx0.next_sn,
			   "no number, but the counter is not at its end");
		return;
	}
	FUZZ_CHECK(!onrp_sec_tx_spent(&tx0), "a number after the end");
	FUZZ_CHECK(sn == tx0.next_sn && hpc == tx.hpc, "the next PDU's numbers");
	FUZZ_CHECK(at(hpc, sn) + 1U > sent, "a PDU's (HPC, SN) not above the one before");
	sent = at(hpc, sn) + 1U;
}

/* A PDU on the link's counter (MAC security 01): its HPC is the highest
 * received one's, the one after or the one before, and it is taken once. */
static void link_pdu(uint16_t psn)
{
	uint32_t hpc;

	if (onrp_sec_rx_hpc(&rx, psn, &hpc) != 0) {
		return;
	}
	FUZZ_CHECK((uint64_t)hpc + 1U >= rx.hpc && hpc <= (uint64_t)rx.hpc + 1U,
		   "an HPC round the counter's end");
	onrp_sec_rx_accept(&rx, hpc, psn);
	FUZZ_CHECK(onrp_sec_rx_hpc(&rx, psn, &hpc) == -EALREADY, "taken twice");
}

/* A PDU with its own HPC: taken only within the step above the highest
 * received (one back for a late one) or above ours, and only once. The
 * rule is said here a second time, in 64 bits, on purpose: said in 32
 * bits, as sec_ctr.c once had it, it takes an HPC round the counter's
 * end, and this check fails over the kept inputs. */
static void own_hpc(uint32_t hpc, uint16_t psn, bool any)
{
	if (onrp_sec_link_check(&rx, &tx, hpc, psn) != 0) {
		return;
	}
	FUZZ_CHECK((any && (uint64_t)hpc + 1U >= rx.hpc &&
		    hpc <= (uint64_t)rx.hpc + ONRP_SEC_HPC_STEP) ||
			   (hpc >= tx.hpc && hpc <= (uint64_t)tx.hpc + ONRP_SEC_HPC_STEP),
		   "an HPC further than the step is taken");
	onrp_sec_rx_accept(&rx, hpc, psn);
	FUZZ_CHECK(onrp_sec_link_check(&rx, &tx, hpc, psn) == -EALREADY, "taken twice (own HPC)");
}

/* A new association: past the last one by more than the step, or — no
 * room below the last HPC — a new counter as the MAC draws it (true). */
static bool associate_again(uint32_t random, bool any)
{
	const struct onrp_sec_tx_ctr tx0 = tx;

	onrp_sec_tx_leap(&tx, &rx);
	if (!onrp_sec_tx_spent(&tx)) {
		FUZZ_CHECK(tx.hpc > (uint64_t)tx0.hpc + ONRP_SEC_HPC_STEP &&
				   (!any || tx.hpc > (uint64_t)rx.hpc + ONRP_SEC_HPC_STEP),
			   "a new association within reach of the last one");
		return false;
	}
	onrp_sec_tx_init(&tx, random, (uint16_t)random);
	FUZZ_CHECK(tx.hpc <= ONRP_SEC_HPC_FIRST_MAX, "a first HPC from the upper half");
	onrp_sec_rx_init(&rx);
	sent = 0;
	return true;
}

void mac_sec_counters(struct fuzz_in *in)
{
	uint32_t hpc;

	onrp_sec_rx_init(&rx);
	tx.hpc = start_hpc(fuzz_u16(in));
	tx.next_sn = fuzz_u16(in) & ONRP_MAC_SN_MAX;
	sent = 0;
	while (fuzz_left(in) >= 4U) {
		const struct onrp_sec_tx_ctr tx0 = tx;
		const bool any = rx.state != 0;
		uint64_t top = at(rx.hpc, rx.psn);
		uint8_t op = fuzz_u8(in);
		uint8_t far = fuzz_u8(in);
		uint16_t psn = fuzz_u16(in) & ONRP_MAC_SN_MAX;

		switch (op % 7U) {
		case 0:
			link_pdu(psn);
			break;
		case 1: /* a PDU with its own HPC, near the link's or far from it */
			own_hpc(near(any ? rx.hpc : tx.hpc, far) +
					((op & 0x80U) != 0 ? (uint32_t)psn << 4 : 0U),
				psn, any);
			break;
		case 2:
			send_next();
			break;
		case 3: /* at the last HPC there is none above: the end */
			hpc = onrp_sec_tx_bump_hpc(&tx);
			FUZZ_CHECK(tx0.hpc == ONRP_SEC_HPC_LAST ? onrp_sec_tx_spent(&tx)
								: hpc == tx0.hpc + 1U,
				   "bump");
			break;
		case 4: /* the peer's Resynchronizing HPC */
			(void)onrp_sec_tx_adopt(&tx, near(tx.hpc, far));
			break;
		case 5:
			hpc = ((uint32_t)far << 24) | ((uint32_t)psn << 8) | op;
			if (associate_again(hpc, any)) {
				continue; /* a new counter: nothing to compare with */
			}
			break;
		default: /* our Resynchronizing HPC went out: the peer answers on it */
			onrp_sec_rx_expect(&rx, onrp_sec_tx_bump_hpc(&tx));
			top = at(rx.hpc, rx.psn);
			break;
		}
		FUZZ_CHECK(tx.hpc >= tx0.hpc, "the transmit HPC went back");
		FUZZ_CHECK(!onrp_sec_tx_spent(&tx0) || onrp_sec_tx_spent(&tx), "back from the end");
		FUZZ_CHECK(!any || at(rx.hpc, rx.psn) >= top, "the highest received went back");
	}
}
