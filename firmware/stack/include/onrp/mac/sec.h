// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC security mode 1 — ETSI TS 103 636-4 V2.2.1 cl. 5.9.1,
 * 6.3.1, 6.3.2, 6.4.3.1. Rule S1 (doc/architecture.org).
 *
 * Mode 1 uses two AES-128 keys (cl. 5.9.1.1):
 *  - MIC (cl. 5.9.1.2): AES-CMAC (NIST SP 800-38B) with the integrity
 *    key over the complete plaintext MAC PDU — MAC Header Type, common
 *    header, every mux header and SDU — truncated to its first 5 octets
 *    and appended.
 *  - Ciphering (cl. 5.9.1.3): AES-CTR with the cipher key over the
 *    ciphered part *including the MIC* (Fig. 6.3.1-1). It starts right
 *    after the MAC common header (MAC security 01), or right after the
 *    MAC Security Info IE (10, Table 6.3.2-1). Cl. 5.9.1.3 says "from the
 *    MAC Security info IE onwards", but that IE carries the HPC needed to
 *    decipher: Table 6.3.2-1 ("immediately after") is followed (impl.).
 *    IEs in front of the Security Info IE stay plain text.
 *  - IV, the initial counter block (Table 5.9.1.3-1, bit 0 = MSB):
 *    TX Long RD ID (32) | RX Long RD ID (32) | HPC (32) | PSN (12) |
 *    block counter (20), the counter 0 for the first 16 ciphered octets
 *    (impl.: "first 16 byte block of the MAC PDU" read as the first
 *    block of the ciphered part). Beacons: RX ID = broadcast, PSN = 0;
 *    DATA / Unicast / RD Broadcasting: PSN = MAC sequence number.
 *    RD Broadcasting has no receiver: RX ID = broadcast (impl., per
 *    Table 4.2.3.2-1).
 *  - HPC: +1 whenever the 12-bit sequence number wraps to 0 (cl.
 *    5.9.1.3); a beacon's HPC increases by at least one per beacon and
 *    always travels in its Security Info IE.
 *
 * S1: a beacon carries IV type "One time HPC" only — onrp_sec_seal()
 * refuses anything else in a beacon. A beacon's HPC never changes a
 * link's counters; links (re)synchronise by unicast only.
 *
 * Crypto: software AES-128 in the application image, no PSA / TF-M on
 * the data path (doc/stack/mac.org, "Crypto for MAC security"): CMAC and
 * CTR (src/mac/sec/crypto.c) on a block cipher backend (aes.h) — portable
 * C by default, nrf_oberon optionally (CONFIG_ONRP_MAC_SEC_AES_*). Keys
 * are expanded once at import; sealing and opening take no lock, allocate
 * nothing and never block, so they may run in interrupt context (the
 * HARQ responder). A key pair must not be re-imported or destroyed while
 * a PDU is being sealed or opened with it.
 */

#ifndef ONRP_MAC_SEC_API_H_
#define ONRP_MAC_SEC_API_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/hdr.h>
#include <onrp/mac/ie.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_SEC_KEY_LEN 16U
#define ONRP_SEC_MIC_LEN 5U  /* cl. 5.9.1.2: CMAC truncated to 5 octets */
#define ONRP_SEC_IV_LEN  16U

/* ---- Keys ------------------------------------------------------------------------ */

/* An AES-128 encryption key as the block cipher backend expanded it
 * (src/mac/sec/aes.h). Internal layout: 61 words hold either backend's
 * form (portable: 44 round key words; nrf_oberon: its ECB context). */
#define ONRP_SEC_AES_KEY_WORDS 61U

struct onrp_sec_aes_key {
	uint32_t w[ONRP_SEC_AES_KEY_WORDS];
};

/* One key pair (one Key Index, cl. 6.4.3.1), expanded at import. The
 * fields are internal. */
struct onrp_sec_keys {
	struct onrp_sec_aes_key integrity;
	struct onrp_sec_aes_key cipher;
	uint8_t cmac_k1[16]; /* CMAC subkeys of the integrity key (SP 800-38B 6.1) */
	uint8_t cmac_k2[16];
	bool ready;          /* imported; seal / open fail with -EIO otherwise */
};

/* Import (expand) the integrity and the cipher key into k. 0 or -EINVAL. */
int onrp_sec_keys_import(struct onrp_sec_keys *k, const uint8_t integrity_key[16],
			  const uint8_t cipher_key[16]);
/* Wipe k; using it afterwards fails with -EIO. */
void onrp_sec_keys_destroy(struct onrp_sec_keys *k);

/* Key check value (impl., not in TS 103 636-4): the first
 * ONRP_SEC_KCV_LEN octets of AES-128(key, 0^128), the usual KCV of key
 * handling — two devices compare it to see whether they hold the same
 * key without showing it. For the integrity key these are the first 24
 * of the 128 bits of CMAC's L (SP 800-38B 6.1); the other 104 stay
 * secret, so it does not help a forgery. */
#define ONRP_SEC_KCV_LEN 3U

void onrp_sec_key_check_value(const uint8_t key[16], uint8_t kcv[ONRP_SEC_KCV_LEN]);

/* ---- IV (Table 5.9.1.3-1) ----------------------------------------------------------- */

struct onrp_sec_iv {
	uint32_t tx_id; /* Long RD ID of the transmitter */
	uint32_t rx_id; /* Long RD ID of the receiver, or broadcast */
	uint32_t hpc;
	uint16_t psn;   /* 12 bit */
};

/* The 16-octet initial counter block (block counter 0). */
void onrp_sec_iv_build(const struct onrp_sec_iv *iv, uint8_t block[ONRP_SEC_IV_LEN]);

/* IV for a PDU with header h: IDs and PSN from the header (cl. 5.9.1.3).
 * The DATA MAC PDU header carries no addresses: data_tx_id / data_rx_id
 * (the link's Long RD IDs) are used for it and ignored otherwise. */
int onrp_sec_iv_from_hdr(const struct onrp_mac_hdr *h, uint32_t hpc, uint32_t data_tx_id,
			  uint32_t data_rx_id, struct onrp_sec_iv *iv);

/* ---- PDU protection --------------------------------------------------------------- */

/* The plain-text part of a secured PDU. */
struct onrp_sec_pdu {
	struct onrp_mac_hdr hdr;
	size_t hdr_len;          /* MAC Header Type + common header */
	size_t cipher_off;       /* first ciphered octet */
	bool sec_ie;             /* MAC security 10: a Security Info IE ends the plain part */
	bool sec_ie_hpc;         /* it is the 5-octet form (else payload length 0) */
	struct onrp_mac_sec_info info; /* valid if sec_ie_hpc */
};

/* Parse the plain-text part of a PDU with MAC security 01 / 10 (before
 * sealing, or as received before opening). -EINVAL: MAC security 00.
 * -EBADMSG: no Security Info IE although signalled, or a beacon without
 * the HPC form (cl. 5.9.1.3: beacons always carry the HPC). */
int onrp_sec_pdu_inspect(const uint8_t *pdu, size_t len, struct onrp_sec_pdu *sp);

/* Secure a complete plaintext PDU of len octets in place: append the
 * MIC and cipher (cl. 5.9.1.2, 5.9.1.3). cap ≥ len + ONRP_SEC_MIC_LEN.
 * iv must match the PDU (header IDs / PSN, the Security Info IE's HPC),
 * else -EINVAL; a beacon with an IV type other than One time HPC is
 * refused (S1). Returns the new length. */
int onrp_sec_seal(const struct onrp_sec_keys *k, const struct onrp_sec_iv *iv,
		   uint8_t *pdu, size_t len, size_t cap);

/* Decipher a received PDU in place and verify its MIC. Returns the
 * plaintext length (len − ONRP_SEC_MIC_LEN), or -EBADMSG if the MIC
 * is wrong — the PDU is then garbage and must be discarded (cl.
 * 5.9.1.2). -EINVAL: iv does not match the PDU; -EMSGSIZE: too short.
 * The HPC: from the Security Info IE (onrp_sec_pdu_inspect) if it
 * carries one, else from onrp_sec_rx_hpc(). */
int onrp_sec_open(const struct onrp_sec_keys *k, const struct onrp_sec_iv *iv,
		   uint8_t *pdu, size_t len);

/* As onrp_sec_open() with the first of n key pairs whose MIC matches
 * (NULL or not imported: skipped); a wrong one leaves the PDU as it was.
 * *used: its position. For a PDU that does not name its key (no Security
 * Info IE with the Key Index) while two pairs are in use (rekey, K2):
 * each further try is one more chance for a forged MIC (impl.). */
int onrp_sec_open_any(const struct onrp_sec_keys *const k[], size_t n,
		       const struct onrp_sec_iv *iv, uint8_t *pdu, size_t len, size_t *used);

/* ---- Counters (cl. 5.9.1.1, 5.9.1.3) ------------------------------------------------- */

/* The ends of the counter (S1; cl. 5.9.1.1: it only grows and no value is
 * used twice with the same keys, so it must not wrap). (HPC, SN) is one
 * 44-bit number; 0xFFFFFFFF is the last HPC there is.
 *  - A new counter is drawn from the lower half of the range
 *    (onrp_sec_tx_init(): 0x7FFFFFFF at most; its first PDU's HPC is one
 *    more where its first SN is 0), so the end is at least 2^31 - 1 HPCs
 *    away and no link starts beside it by chance. The HPC grows by 1
 *    every 4096 PDUs (the sequence number's wrap): 2^31 x 4096 = 8.8e12
 *    PDUs, 2787 years at one PDU every 10 ms frame. By 1 with a
 *    resynchronisation, which a stranger can cause once per occurrence of
 *    a slot with a PDU that does not open: 2^31 of them, 248 days at a
 *    slot in every frame. By ONRP_SEC_HPC_STEP + 1 = 65 with a new
 *    association on a counter that goes on: 33 million associations, 10
 *    years at one every 10 s.
 *  - At the end the counter stops: onrp_sec_tx_next() gives no further
 *    number (-EOVERFLOW), and a receiver takes no PDU past it. The
 *    standard has no procedure for it: its counters start anew with new
 *    keys only. The MAC ends such a link as a lost one, and the next
 *    association begins on a newly drawn counter, as after a restart
 *    (impl.).
 * A peer's HPC is taken from the whole range: the format has 32 bits. */
#define ONRP_SEC_HPC_LAST      0xFFFFFFFFU
#define ONRP_SEC_HPC_FIRST_MAX 0x7FFFFFFFU

/* TX side of one link: the MAC sequence number and the HPC. */
struct onrp_sec_tx_ctr {
	uint32_t hpc;
	uint16_t next_sn;
};

/* A new counter from two random numbers (cl. 5.9.1.1: the initial HPC
 * shall be a true random value): it starts at the lower 31 bits of
 * hpc_random (at most ONRP_SEC_HPC_FIRST_MAX), the first SN is the lower
 * 12 bits of first_sn. The first PDU's HPC is that start, or one more when
 * its SN is 0 (onrp_sec_tx_next(), cl. 5.9.1.3): 0x80000000 at most. */
void onrp_sec_tx_init(struct onrp_sec_tx_ctr *c, uint32_t hpc_random, uint16_t first_sn);
/* SN and HPC for the next PDU: SN + 1 mod 4096, HPC + 1 when the SN is 0.
 * 0, or -EOVERFLOW: the counter is at its end (the PDU with HPC
 * 0xFFFFFFFF and SN 4095 went, or a resynchronisation or a new
 * association found no HPC above) — no number is given and nothing is
 * sent on this counter any more. */
int onrp_sec_tx_next(struct onrp_sec_tx_ctr *c, uint16_t *sn, uint32_t *hpc);
/* True once onrp_sec_tx_next() gives no further number. */
bool onrp_sec_tx_spent(const struct onrp_sec_tx_ctr *c);
/* Initiating / resynchronising (IV type Resynchronizing HPC or One time
 * HPC with HPC request): "increase the HPC at least by one". Call it
 * before onrp_sec_tx_next(); a PDU's HPC (and the one its Security Info
 * IE carries) is always what onrp_sec_tx_next() returns. Returns the HPC
 * now; at 0xFFFFFFFF there is none above: the counter is at its end. */
uint32_t onrp_sec_tx_bump_hpc(struct onrp_sec_tx_ctr *c);
/* Take over a Resynchronizing HPC the peer sent ("use the obtained HPC
 * for receiving and transmitting", Table 6.4.3.1-2). Only forward: an
 * HPC below ours could repeat IVs we already used, -EALREADY (impl.);
 * the MAC then resynchronises with its own, higher HPC. */
int onrp_sec_tx_adopt(struct onrp_sec_tx_ctr *c, uint32_t hpc);
struct onrp_sec_rx_ctr;
/* A new association on a counter that goes on: past all the last one sent
 * and received (rx), and by more than ONRP_SEC_HPC_STEP, so that
 * onrp_sec_link_check() takes nothing of the last one any more (impl.).
 * Without that much room below 0xFFFFFFFF the counter is at its end
 * (onrp_sec_tx_spent()): the caller draws a new one. */
void onrp_sec_tx_leap(struct onrp_sec_tx_ctr *c, const struct onrp_sec_rx_ctr *rx);

/* RX side of one link. Tracks the highest (HPC, PSN) received and a
 * window behind it, so PDUs reordered by parallel HARQ processes still
 * get the right HPC and replays are refused (impl.: the spec gives only
 * the in-order rule). */
#define ONRP_SEC_RX_WINDOW 32U

struct onrp_sec_rx_ctr {
	uint32_t hpc;    /* of the highest PDU accepted */
	uint16_t psn;
	uint32_t window; /* bit i: highest − i accepted */
	uint8_t state;   /* internal */
};

void onrp_sec_rx_init(struct onrp_sec_rx_ctr *c);
/* We sent a Resynchronizing HPC: the peer uses it from now on (its
 * first PDU with PSN 0 already counts as wrapped: HPC + 1). */
void onrp_sec_rx_expect(struct onrp_sec_rx_ctr *c, uint32_t hpc);
/* A MIC-verified unicast PDU carried a Resynchronizing HPC (S1: never
 * from a beacon): restart the counter at it. */
void onrp_sec_rx_sync(struct onrp_sec_rx_ctr *c, uint32_t hpc, uint16_t psn);
/* HPC for a received PSN (in order: +1 when the PSN wrapped, cl.
 * 5.9.1.3). -ENOENT: no HPC known yet; -EALREADY: replay, older than
 * the window, or outside the counter — past HPC 0xFFFFFFFF, where the
 * sender stops, or before HPC 0: no PDU of the link is there. */
int onrp_sec_rx_hpc(const struct onrp_sec_rx_ctr *c, uint16_t psn, uint32_t *hpc);
/* A PDU that carries its HPC (Security Info IE): 0 if (hpc, psn) is
 * newer than the highest accepted, or inside the window and not seen;
 * -EALREADY for a replay or one older than the window. Without a
 * reference (nothing accepted yet) everything is new; after
 * onrp_sec_rx_expect() only (hpc, 0) and later. */
int onrp_sec_rx_check(const struct onrp_sec_rx_ctr *c, uint32_t hpc, uint16_t psn);
/* How far an HPC in a PDU's own Security Info IE may be ahead of the
 * link's (impl.). The two of a link differ by the sequence number's wraps
 * and the resynchronisations the other missed: a few. */
#define ONRP_SEC_HPC_STEP 64U
/* A unicast PDU of a link that carries its HPC (Security Info IE: one time
 * or resynchronising): 0 if onrp_sec_rx_check() takes it and its HPC is
 * the link's — at most ONRP_SEC_HPC_STEP above the highest received (rx) or
 * above our own (tx: a peer that resynchronises goes above both).
 * -EALREADY as onrp_sec_rx_check(); -ERANGE: of another association. Those
 * begin at random HPCs (5.9.1.1), so a recorded PDU of an earlier one is
 * above the present one's every second time: newer alone proves nothing.
 * "Above" does not go round the end: beside HPC 0xFFFFFFFF, HPC 0 is far. */
int onrp_sec_link_check(const struct onrp_sec_rx_ctr *rx, const struct onrp_sec_tx_ctr *tx,
			uint32_t hpc, uint16_t psn);
/* Record a PDU whose MIC verified with that HPC (on the link's counter,
 * or with the HPC of its own Security Info IE once onrp_sec_link_check()
 * passed). */
void onrp_sec_rx_accept(struct onrp_sec_rx_ctr *c, uint32_t hpc, uint16_t psn);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_SEC_API_H_ */
