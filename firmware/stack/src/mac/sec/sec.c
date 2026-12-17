// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC security mode 1, PDU protection — TS 103 636-4 cl. 5.9.1.2
 * (MIC), 5.9.1.3 (ciphering, IV), 6.3.1 (ciphered part), 6.3.2 (MAC
 * security field). Design notes: onrp/mac/sec.h.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/pdu.h>
#include <onrp/mac/sec.h>

#include "crypto.h"

/* The 20-bit block counter of Table 5.9.1.3-1 never wraps below 16 MiB;
 * PDUs here are far shorter, so the backend's 128-bit counter increment
 * gives the same keystream. */
#define PDU_MAX 0xFFFFU

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24);
	p[1] = (uint8_t)(v >> 16);
	p[2] = (uint8_t)(v >> 8);
	p[3] = (uint8_t)v;
}

void onrp_sec_iv_build(const struct onrp_sec_iv *iv, uint8_t block[ONRP_SEC_IV_LEN])
{
	uint16_t psn = iv->psn & ONRP_MAC_SN_MAX;

	/* Table 5.9.1.3-1: bits 0-31 TX ID, 32-63 RX ID, 64-95 HPC,
	 * 96-107 PSN, 108-127 block counter (0). */
	put_be32(&block[0], iv->tx_id);
	put_be32(&block[4], iv->rx_id);
	put_be32(&block[8], iv->hpc);
	block[12] = (uint8_t)(psn >> 4);
	block[13] = (uint8_t)((psn & 0xF) << 4);
	block[14] = 0;
	block[15] = 0;
}

int onrp_sec_iv_from_hdr(const struct onrp_mac_hdr *h, uint32_t hpc, uint32_t data_tx_id,
			  uint32_t data_rx_id, struct onrp_sec_iv *iv)
{
	if (h == NULL || iv == NULL) {
		return -EINVAL;
	}
	iv->hpc = hpc;
	iv->psn = h->sn;
	iv->tx_id = h->tx_addr;
	switch (h->type) {
	case ONRP_MAC_HDR_BEACON:
		/* cl. 5.9.1.3: RX ID = broadcast, PSN = 0. */
		iv->rx_id = ONRP_MAC_LONG_ID_BROADCAST;
		iv->psn = 0;
		break;
	case ONRP_MAC_HDR_UNICAST:
		iv->rx_id = h->rx_addr;
		break;
	case ONRP_MAC_HDR_RD_BROADCAST:
		/* No receiver: broadcast (impl., Table 4.2.3.2-1). */
		iv->rx_id = ONRP_MAC_LONG_ID_BROADCAST;
		break;
	case ONRP_MAC_HDR_DATA:
		/* No addresses in the header: the link's (cl. 5.9.1.3 "set
		 * the Long RD ID of the transmitter and of the receiver"). */
		iv->tx_id = data_tx_id;
		iv->rx_id = data_rx_id;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

int onrp_sec_pdu_inspect(const uint8_t *pdu, size_t len, struct onrp_sec_pdu *sp)
{
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;
	int n;

	if (pdu == NULL || sp == NULL) {
		return -EINVAL;
	}
	memset(sp, 0, sizeof(*sp));
	n = onrp_mac_pdu_parse(pdu, len, &sp->hdr, &it);
	if (n < 0) {
		return n;
	}
	sp->hdr_len = (size_t)n;
	if (sp->hdr.sec == ONRP_MAC_SEC_NONE) {
		return -EINVAL;
	}
	if (sp->hdr.sec == ONRP_MAC_SEC_NO_IE) {
		/* Table 6.3.2-1: ciphered part right after the common
		 * header. A beacon has no PSN and needs the HPC IE. */
		sp->cipher_off = sp->hdr_len;
		return sp->hdr.type == ONRP_MAC_HDR_BEACON ? -EBADMSG : 0;
	}
	/* MAC security 10: IEs before the Security Info IE are plain text
	 * (cl. 5.9.1.3); the ciphered part starts right after it. */
	for (;;) {
		n = onrp_mac_ie_next(&it, &ie);
		if (n <= 0) {
			return n < 0 ? n : -EBADMSG; /* signalled, but not there */
		}
		if (ie.type == ONRP_MAC_IE_SEC_INFO_SHORT) {
			break;
		}
		if (ie.type == ONRP_MAC_IE_SEC_INFO) {
			n = onrp_mac_ie_parse(&ie, &v);
			if (n < 0) {
				return n;
			}
			sp->sec_ie_hpc = true;
			sp->info = v.sec_info;
			break;
		}
	}
	sp->sec_ie = true;
	sp->cipher_off = it.pos;
	/* cl. 5.9.1.3: a beacon includes "a MAC Security info IE with HPC". */
	if (sp->hdr.type == ONRP_MAC_HDR_BEACON && !sp->sec_ie_hpc) {
		return -EBADMSG;
	}
	return 0;
}

/* iv must be the one the header and the Security Info IE imply. */
static bool iv_matches(const struct onrp_sec_pdu *sp, const struct onrp_sec_iv *iv)
{
	struct onrp_sec_iv want;
	uint32_t hpc = sp->sec_ie_hpc ? sp->info.hpc : iv->hpc;

	if (onrp_sec_iv_from_hdr(&sp->hdr, hpc, iv->tx_id, iv->rx_id, &want) != 0) {
		return false;
	}
	return want.tx_id == iv->tx_id && want.rx_id == iv->rx_id && want.hpc == iv->hpc &&
	       want.psn == (iv->psn & ONRP_MAC_SN_MAX);
}

static int cipher(const struct onrp_sec_keys *k, const struct onrp_sec_iv *iv,
		  uint8_t *p, size_t len)
{
	uint8_t block[ONRP_SEC_IV_LEN];

	onrp_sec_iv_build(iv, block);
	return onrp_sec_crypto_ctr(k, block, p, len);
}

int onrp_sec_seal(const struct onrp_sec_keys *k, const struct onrp_sec_iv *iv,
		   uint8_t *pdu, size_t len, size_t cap)
{
	struct onrp_sec_pdu sp;
	uint8_t mac[16];
	int err;

	if (k == NULL || iv == NULL || pdu == NULL || len > PDU_MAX) {
		return -EINVAL;
	}
	/* Our own PDU: anything malformed is a bad argument. */
	if (onrp_sec_pdu_inspect(pdu, len, &sp) != 0 || !iv_matches(&sp, iv)) {
		return -EINVAL;
	}
	/* S1: a beacon never carries Resynchronizing HPC (nor the HPC
	 * request) — only One time HPC. */
	if (sp.hdr.type == ONRP_MAC_HDR_BEACON && sp.info.iv_type != ONRP_MAC_IV_ONE_TIME_HPC) {
		return -EINVAL;
	}
	if (cap < len + ONRP_SEC_MIC_LEN) {
		return -ENOBUFS;
	}
	/* cl. 5.9.1.2: MIC over the complete PDU, truncated to 5 octets,
	 * appended; then cl. 5.9.1.3 ciphers it together with the rest. */
	err = onrp_sec_crypto_cmac(k, pdu, len, mac);
	if (err) {
		return err;
	}
	memcpy(pdu + len, mac, ONRP_SEC_MIC_LEN);
	memset(mac, 0, sizeof(mac));
	err = cipher(k, iv, pdu + sp.cipher_off, len + ONRP_SEC_MIC_LEN - sp.cipher_off);
	return err ? err : (int)(len + ONRP_SEC_MIC_LEN);
}

int onrp_sec_open(const struct onrp_sec_keys *k, const struct onrp_sec_iv *iv,
		   uint8_t *pdu, size_t len)
{
	struct onrp_sec_pdu sp;
	uint8_t mac[16];
	uint8_t diff = 0;
	size_t plain;
	int err;

	if (k == NULL || iv == NULL || pdu == NULL || len > PDU_MAX + ONRP_SEC_MIC_LEN) {
		return -EINVAL;
	}
	err = onrp_sec_pdu_inspect(pdu, len, &sp);
	if (err) {
		return err;
	}
	if (len < sp.cipher_off + ONRP_SEC_MIC_LEN) {
		return -EMSGSIZE;
	}
	if (!iv_matches(&sp, iv)) {
		return -EINVAL;
	}
	err = cipher(k, iv, pdu + sp.cipher_off, len - sp.cipher_off);
	if (err) {
		return err;
	}
	plain = len - ONRP_SEC_MIC_LEN;
	err = onrp_sec_crypto_cmac(k, pdu, plain, mac);
	if (err) {
		return err;
	}
	/* cl. 5.9.1.2: a wrong MIC discards the complete PDU. Compared in
	 * constant time. */
	for (size_t i = 0; i < ONRP_SEC_MIC_LEN; i++) {
		diff |= mac[i] ^ pdu[plain + i];
	}
	memset(mac, 0, sizeof(mac));
	return diff == 0 ? (int)plain : -EBADMSG;
}

/* CTR (cl. 5.9.1.3): the same keystream once more gives back what a
 * failed onrp_sec_open() deciphered. */
static void recipher(const struct onrp_sec_keys *k, const struct onrp_sec_iv *iv, uint8_t *pdu,
		     size_t len)
{
	struct onrp_sec_pdu sp;

	if (onrp_sec_pdu_inspect(pdu, len, &sp) == 0 && len >= sp.cipher_off) {
		(void)cipher(k, iv, pdu + sp.cipher_off, len - sp.cipher_off);
	}
}

int onrp_sec_open_any(const struct onrp_sec_keys *const k[], size_t n,
		       const struct onrp_sec_iv *iv, uint8_t *pdu, size_t len, size_t *used)
{
	for (size_t i = 0; i < n; i++) {
		if (k[i] == NULL || !k[i]->ready) {
			continue;
		}

		int r = onrp_sec_open(k[i], iv, pdu, len);

		if (r != -EBADMSG) {
			if (r >= 0 && used != NULL) {
				*used = i;
			}
			return r;
		}
		recipher(k[i], iv, pdu, len);
	}
	return -EBADMSG;
}
