// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core, shared by its files. Not an API.
 *
 *   core.c       instance, upper-layer requests, input dispatch, timing
 *   ft.c         FT: frame grid, test broadcast
 *   pt.c         PT: listening, decoding, indications
 *   test_pdu.c   the 4.2c test PDU through the codec
 */

#ifndef ONRP_MAC_CORE_PRIV_H_
#define ONRP_MAC_CORE_PRIV_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>

/* ---- Operation handles: kind(4) | generation(4) | sequence(24) ------------- */

enum mac_handle_kind {
	MAC_H_FT_TX = 1,
	MAC_H_PT_RX = 2,
};

#define MAC_HANDLE(mac, kind, seq)                                                 \
	(((uint32_t)(kind) << 28) | ((uint32_t)((mac)->gen & 0xFU) << 24) |          \
	 ((uint32_t)(seq) & 0xFFFFFFU))
#define MAC_H_KIND(h) ((h) >> 28)
#define MAC_H_GEN(h)  (((h) >> 24) & 0xFU)
#define MAC_H_SEQ(h)  ((h) & 0xFFFFFFU)

/* A PT listens in windows this long (an RX duration is 32-bit ticks). */
#define MAC_PT_LISTEN_TICKS (10U * 1000U * ONRP_PHY_TICKS_PER_MS)

/* ---- core.c ------------------------------------------------------------------ */

void mac_log(const struct onrp_mac *mac, enum onrp_mac_log_level lvl, const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 3, 4)))
#endif
	;
void mac_indicate(const struct onrp_mac *mac, const struct onrp_mac_ind *ind);

/* Earliest start of an `op` scheduled now (stack time `now`): the
 * radio's lead or gap in its current profile, whichever is longer, plus
 * the shell's margin. */
uint64_t mac_earliest(const struct onrp_mac *mac, uint64_t now, enum onrp_phy_op op);

/* ---- ft.c ------------------------------------------------------------------- */

void mac_ft_start(struct onrp_mac *mac, uint64_t now);
void mac_ft_on_timer(struct onrp_mac *mac);
void mac_ft_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* ---- pt.c ------------------------------------------------------------------- */

void mac_pt_start(struct onrp_mac *mac, uint64_t now);
void mac_pt_on_timer(struct onrp_mac *mac);
void mac_pt_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* ---- test_pdu.c ------------------------------------------------------------- */

/* Beacon header (cl. 6.3.3.2) + the OpenNR+ test IE into buf. Returns
 * the length or a negative errno. */
int mac_test_pdu_build(uint8_t *buf, size_t cap, uint32_t network_id, uint32_t long_id,
		       uint32_t seq, uint32_t frame);
/* Decode a received MAC PDU into out (hdr, test fields); 0 or a
 * negative errno. out->pdu / len are set by the caller. */
int mac_pdu_decode(const uint8_t *pdu, size_t len, struct onrp_mac_rx_pdu *out);

#endif /* ONRP_MAC_CORE_PRIV_H_ */
