// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* MAC security mode 1 — TS 103 636-4 cl. 5.9.1; rule S1. */

#include "util.h"
#include "crypto.h"

static const uint8_t key[16] = {0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6,
				0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf, 0x4f, 0x3c};
static const uint8_t key2[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
				 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f};
/* NIST SP 800-38A F.5.1 / RFC 4493 message. */
static const uint8_t msg[64] = {
	0x6b, 0xc1, 0xbe, 0xe2, 0x2e, 0x40, 0x9f, 0x96, 0xe9, 0x3d, 0x7e, 0x11, 0x73, 0x93, 0x17, 0x2a,
	0xae, 0x2d, 0x8a, 0x57, 0x1e, 0x03, 0xac, 0x9c, 0x9e, 0xb7, 0x6f, 0xac, 0x45, 0xaf, 0x8e, 0x51,
	0x30, 0xc8, 0x1c, 0x46, 0xa3, 0x5c, 0xe4, 0x11, 0xe5, 0xfb, 0xc1, 0x19, 0x1a, 0x0a, 0x52, 0xef,
	0xf6, 0x9f, 0x24, 0x45, 0xdf, 0x4f, 0x9b, 0x17, 0xad, 0x2b, 0x41, 0x7b, 0xe6, 0x6c, 0x37, 0x10,
};

static struct onrp_sec_keys keys;  /* integrity = key, cipher = key2 */
static struct onrp_sec_keys same;  /* both = key, for the NIST vectors */

static void *setup(void)
{
	zassert_ok(onrp_sec_keys_import(&keys, key, key2));
	zassert_ok(onrp_sec_keys_import(&same, key, key));
	return NULL;
}

ZTEST(mac_sec, test_cmac_rfc4493)
{
	const uint8_t t0[] = {0xbb, 0x1d, 0x69, 0x29, 0xe9, 0x59, 0x37, 0x28,
			      0x7f, 0xa3, 0x7d, 0x12, 0x9b, 0x75, 0x67, 0x46};
	const uint8_t t16[] = {0x07, 0x0a, 0x16, 0xb4, 0x6b, 0x4d, 0x41, 0x44,
			       0xf7, 0x9b, 0xdd, 0x9d, 0xd0, 0x4a, 0x28, 0x7c};
	const uint8_t t40[] = {0xdf, 0xa6, 0x67, 0x47, 0xde, 0x9a, 0xe6, 0x30,
			       0x30, 0xca, 0x32, 0x61, 0x14, 0x97, 0xc8, 0x27};
	const uint8_t t64[] = {0x51, 0xf0, 0xbe, 0xbf, 0x7e, 0x3b, 0x9d, 0x92,
			       0xfc, 0x49, 0x74, 0x17, 0x79, 0x36, 0x3c, 0xfe};
	uint8_t mac[16];

	zassert_ok(onrp_sec_crypto_cmac(same.integrity, msg, 0, mac));
	zassert_mem_equal(mac, t0, 16);
	zassert_ok(onrp_sec_crypto_cmac(same.integrity, msg, 16, mac));
	zassert_mem_equal(mac, t16, 16);
	zassert_ok(onrp_sec_crypto_cmac(same.integrity, msg, 40, mac));
	zassert_mem_equal(mac, t40, 16);
	zassert_ok(onrp_sec_crypto_cmac(same.integrity, msg, 64, mac));
	zassert_mem_equal(mac, t64, 16);
}

ZTEST(mac_sec, test_ctr_sp800_38a)
{
	const uint8_t ctr0[16] = {0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7,
				  0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff};
	const uint8_t ct[64] = {
		0x87, 0x4d, 0x61, 0x91, 0xb6, 0x20, 0xe3, 0x26, 0x1b, 0xef, 0x68, 0x64, 0x99, 0x0d, 0xb6, 0xce,
		0x98, 0x06, 0xf6, 0x6b, 0x79, 0x70, 0xfd, 0xff, 0x86, 0x17, 0x18, 0x7b, 0xb9, 0xff, 0xfd, 0xff,
		0x5a, 0xe4, 0xdf, 0x3e, 0xdb, 0xd5, 0xd3, 0x5e, 0x5b, 0x4f, 0x09, 0x02, 0x0d, 0xb0, 0x3e, 0xab,
		0x1e, 0x03, 0x1d, 0xda, 0x2f, 0xbe, 0x03, 0xd1, 0x79, 0x21, 0x70, 0xa0, 0xf3, 0x00, 0x9c, 0xee,
	};
	uint8_t buf[64];

	memcpy(buf, msg, sizeof(buf));
	zassert_ok(onrp_sec_crypto_ctr(same.cipher, ctr0, buf, sizeof(buf)));
	zassert_mem_equal(buf, ct, sizeof(ct));
	memcpy(buf, msg, 37); /* partial block, more than one bounce chunk */
	zassert_ok(onrp_sec_crypto_ctr(same.cipher, ctr0, buf, 37));
	zassert_mem_equal(buf, ct, 37);
}

ZTEST(mac_sec, test_iv)
{
	/* Table 5.9.1.3-1: TX ID | RX ID | HPC | PSN (12) | counter (20). */
	const uint8_t want[16] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
				  0x99, 0xAA, 0xBB, 0xCC, 0xAB, 0xC0, 0x00, 0x00};
	struct onrp_sec_iv iv = {0x11223344, 0x55667788, 0x99AABBCC, 0xABC};
	struct onrp_mac_hdr h = {.type = ONRP_MAC_HDR_BEACON, .nid_msb24 = 1,
				  .tx_addr = 7, .sn = 5};
	uint8_t b[16];

	onrp_sec_iv_build(&iv, b);
	zassert_mem_equal(b, want, 16);
	/* Beacon: RX = broadcast, PSN = 0 (cl. 5.9.1.3). */
	zassert_ok(onrp_sec_iv_from_hdr(&h, 9, 0, 0, &iv));
	zassert_equal(iv.tx_id, 7);
	zassert_equal(iv.rx_id, ONRP_MAC_LONG_ID_BROADCAST);
	zassert_equal(iv.psn, 0);
	zassert_equal(iv.hpc, 9);
	h = (struct onrp_mac_hdr){.type = ONRP_MAC_HDR_UNICAST, .sn = 5, .rx_addr = 2,
				   .tx_addr = 3};
	zassert_ok(onrp_sec_iv_from_hdr(&h, 9, 0, 0, &iv));
	zassert_true(iv.tx_id == 3 && iv.rx_id == 2 && iv.psn == 5);
	h = (struct onrp_mac_hdr){.type = ONRP_MAC_HDR_DATA, .sn = 6};
	zassert_ok(onrp_sec_iv_from_hdr(&h, 9, 0x10, 0x20, &iv));
	zassert_true(iv.tx_id == 0x10 && iv.rx_id == 0x20 && iv.psn == 6);
	h = (struct onrp_mac_hdr){.type = ONRP_MAC_HDR_RD_BROADCAST, .sn = 1, .tx_addr = 3};
	zassert_ok(onrp_sec_iv_from_hdr(&h, 9, 0, 0, &iv));
	zassert_equal(iv.rx_id, ONRP_MAC_LONG_ID_BROADCAST);
}

/* Unicast Association-Request-like PDU with MAC security 10 and a One
 * time HPC: header + Security Info IE plain, the rest ciphered. */
static size_t build_assoc(uint8_t *buf, size_t cap, uint32_t hpc, struct onrp_sec_iv *iv)
{
	struct onrp_mac_hdr h = {.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_UNICAST,
				  .sn = 0x123, .rx_addr = 0x101, .tx_addr = 0x2002};
	struct onrp_mac_ie_val si = ie_val(ONRP_MAC_IE_SEC_INFO);
	struct onrp_mac_ie_val at = ie_val(ONRP_MAC_IE_ACCESS_TOKEN);
	struct onrp_mac_ie_val ac = ie_val(ONRP_MAC_IE_ASSOC_CTRL);
	struct onrp_mac_pdu_builder b;

	si.sec_info.hpc = hpc;
	at.access_token.nonce = 0xCAFEF00D;
	ac.assoc_ctrl.cb_m = true;
	zassert_ok(onrp_mac_pdu_begin(&b, buf, cap, &h));
	zassert_ok(onrp_mac_pdu_add(&b, &si));
	zassert_ok(onrp_mac_pdu_add(&b, &at));
	zassert_ok(onrp_mac_pdu_add(&b, &ac));
	zassert_ok(onrp_sec_iv_from_hdr(&h, hpc, 0, 0, iv));
	return b.len;
}

ZTEST(mac_sec, test_seal_composition)
{
	uint8_t pdu[48], plain[48], want[48], mac[16], ivb[16];
	struct onrp_sec_iv iv;
	struct onrp_sec_pdu sp;
	size_t n = build_assoc(pdu, sizeof(pdu), 0x01020304, &iv);
	const size_t off = 11 + 2 + 5; /* header + Security Info IE */

	memcpy(plain, pdu, n);
	zassert_ok(onrp_sec_pdu_inspect(pdu, n, &sp));
	zassert_equal(sp.cipher_off, off);
	zassert_true(sp.sec_ie && sp.sec_ie_hpc);
	zassert_equal(sp.info.hpc, 0x01020304);

	/* Expected, from the primitives: CMAC over the whole plaintext
	 * (cl. 5.9.1.2), 5 octets appended, CTR from cipher_off through the
	 * MIC (cl. 5.9.1.3) with the Table 5.9.1.3-1 IV. */
	memcpy(want, plain, n);
	zassert_ok(onrp_sec_crypto_cmac(keys.integrity, plain, n, mac));
	memcpy(want + n, mac, ONRP_SEC_MIC_LEN);
	onrp_sec_iv_build(&iv, ivb);
	zassert_ok(onrp_sec_crypto_ctr(keys.cipher, ivb, want + off, n + 5 - off));

	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, n, sizeof(pdu)), (int)n + 5);
	zassert_mem_equal(pdu, want, n + 5);
	zassert_mem_equal(pdu, plain, off, "plain part untouched");
	zassert_true(memcmp(pdu + off, plain + off, n - off) != 0, "ciphered");

	zassert_equal(onrp_sec_open(&keys, &iv, pdu, n + 5), (int)n);
	zassert_mem_equal(pdu, plain, n);
}

ZTEST(mac_sec, test_tamper)
{
	uint8_t sealed[48], pdu[48];
	struct onrp_sec_iv iv;
	size_t n = build_assoc(sealed, sizeof(sealed), 77, &iv);
	int len = onrp_sec_seal(&keys, &iv, sealed, n, sizeof(sealed));
	struct onrp_sec_keys wrong;

	zassert_equal(len, (int)n + 5);
	/* Every single bit flip in the ciphered part or the MIC is caught. */
	for (int i = 18; i < len; i++) {
		for (int bit = 0; bit < 8; bit++) {
			memcpy(pdu, sealed, len);
			pdu[i] ^= 1U << bit;
			zassert_equal(onrp_sec_open(&keys, &iv, pdu, len), -EBADMSG,
				      "octet %d bit %d", i, bit);
		}
	}
	/* The plain header is covered by the MIC too (Fig. 6.3.1-1). */
	memcpy(pdu, sealed, len);
	pdu[10] ^= 0x01; /* transmitter address */
	iv.tx_id ^= 0x01;
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, len), -EBADMSG);
	iv.tx_id ^= 0x01;
	/* Wrong keys. */
	zassert_ok(onrp_sec_keys_import(&wrong, key2, key2));
	memcpy(pdu, sealed, len);
	zassert_equal(onrp_sec_open(&wrong, &iv, pdu, len), -EBADMSG);
	onrp_sec_keys_destroy(&wrong);
	/* An IV that does not match the PDU is refused before deciphering. */
	memcpy(pdu, sealed, len);
	iv.hpc++;
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, len), -EINVAL);
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, 17), -EMSGSIZE); /* IE cut */
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, 20), -EMSGSIZE); /* no MIC */
}

ZTEST(mac_sec, test_data_ack_no_ie)
{
	/* T2 ACK with MAC security 01 (PSN = MAC SN, ciphered right after
	 * the common header): 5 + 5 octets; IDs and HPC from the link. */
	struct onrp_mac_hdr h = {.sec = ONRP_MAC_SEC_NO_IE, .type = ONRP_MAC_HDR_DATA,
				  .sn = 0};
	struct onrp_mac_pdu_builder b;
	struct onrp_sec_iv iv, bad;
	uint8_t pdu[16], plain[16], copy[16];

	zassert_ok(onrp_mac_pdu_begin(&b, pdu, sizeof(pdu), &h));
	zassert_ok(onrp_mac_pdu_add_time_corr(&b, 12));
	memcpy(plain, pdu, b.len);
	zassert_ok(onrp_sec_iv_from_hdr(&h, 1000, 0x101, 0x2002, &iv));
	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, 9), -ENOBUFS);
	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu)), 10);
	zassert_mem_equal(pdu, plain, 3, "header stays plain");

	bad = iv;
	bad.hpc = 999; /* wrong link HPC: wrong keystream, MIC fails */
	memcpy(copy, pdu, 10);
	zassert_equal(onrp_sec_open(&keys, &bad, copy, 10), -EBADMSG);
	bad = (struct onrp_sec_iv){0x2002, 0x101, 1000, 0}; /* other direction */
	memcpy(copy, pdu, 10);
	zassert_equal(onrp_sec_open(&keys, &bad, copy, 10), -EBADMSG);
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, 10), 5);
	zassert_mem_equal(pdu, plain, 5);
}

ZTEST(mac_sec, test_plain_ies_first)
{
	/* cl. 5.9.1.3: IEs sent as plain text come before the Security Info
	 * IE "with payload length 0"; ciphering starts after it. */
	struct onrp_mac_hdr h = {.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_UNICAST,
				  .sn = 4, .rx_addr = 1, .tx_addr = 2};
	struct onrp_mac_ie_val v = ie_val(ONRP_MAC_IE_KEEP_ALIVE);
	struct onrp_mac_pdu_builder b;
	struct onrp_sec_iv iv;
	const uint8_t data[] = {1, 2, 3, 4, 5, 6};
	uint8_t pdu[40];

	zassert_ok(onrp_mac_pdu_begin(&b, pdu, sizeof(pdu), &h));
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	v = ie_val(ONRP_MAC_IE_SEC_INFO_SHORT);
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	zassert_ok(onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_UP_FLOW1, data, sizeof(data)));
	zassert_ok(onrp_sec_iv_from_hdr(&h, 55, 0, 0, &iv));
	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu)), (int)b.len + 5);
	zassert_equal(pdu[11], 0xC2); /* Keep alive still readable */
	zassert_equal(pdu[12], 0xD0); /* Security Info, payload length 0 */
	zassert_true(pdu[13] != 0x43 || pdu[14] != 6);
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, b.len + 5), (int)b.len);
	zassert_mem_equal(pdu + 15, data, sizeof(data));
}

ZTEST(mac_sec, test_beacon_s1)
{
	struct onrp_mac_hdr h = {.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_BEACON,
				  .nid_msb24 = 0x123456, .tx_addr = 0x101};
	struct onrp_mac_ie_val si = ie_val(ONRP_MAC_IE_SEC_INFO);
	struct onrp_mac_ie_val cb = ie_val(ONRP_MAC_IE_CLUSTER_BEACON);
	struct onrp_mac_pdu_builder b;
	struct onrp_sec_iv iv;
	uint8_t pdu[40];
	int r;

	si.sec_info = (struct onrp_mac_sec_info){.iv_type = ONRP_MAC_IV_RESYNC_HPC, .hpc = 8};
	cb.cb.cb_period = 6;
	zassert_ok(onrp_mac_pdu_begin(&b, pdu, sizeof(pdu), &h));
	zassert_ok(onrp_mac_pdu_add(&b, &si));
	zassert_ok(onrp_mac_pdu_add(&b, &cb));
	zassert_ok(onrp_sec_iv_from_hdr(&h, 8, 0, 0, &iv));
	/* S1: never "Resynchronizing HPC" (nor the HPC request) in a beacon.
	 * The IV type is in the octet after the mux header (type, length). */
	const size_t SEC_OCTET = ONRP_MAC_HDR_LEN_BEACON + 2;

	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu)), -EINVAL);
	pdu[SEC_OCTET] = (pdu[SEC_OCTET] & 0xF0) | ONRP_MAC_IV_ONE_TIME_HPC_REQ;
	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu)), -EINVAL);
	pdu[SEC_OCTET] = (pdu[SEC_OCTET] & 0xF0) | ONRP_MAC_IV_ONE_TIME_HPC;
	r = onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu));
	zassert_equal(r, (int)b.len + 5, "%d", r);
	zassert_equal(onrp_sec_open(&keys, &iv, pdu, b.len + 5), (int)b.len);

	/* A beacon needs the HPC form of the Security Info IE. */
	h.sec = ONRP_MAC_SEC_NO_IE;
	zassert_ok(onrp_mac_pdu_begin(&b, pdu, sizeof(pdu), &h));
	zassert_ok(onrp_mac_pdu_add(&b, &cb));
	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu)), -EINVAL);
	h.sec = ONRP_MAC_SEC_WITH_IE;
	si = ie_val(ONRP_MAC_IE_SEC_INFO_SHORT);
	zassert_ok(onrp_mac_pdu_begin(&b, pdu, sizeof(pdu), &h));
	zassert_ok(onrp_mac_pdu_add(&b, &si));
	zassert_equal(onrp_sec_seal(&keys, &iv, pdu, b.len, sizeof(pdu)), -EINVAL);
}

ZTEST(mac_sec, test_inspect_errors)
{
	const uint8_t plain[] = {0x00, 0x00, 0x01};               /* security 00 */
	const uint8_t no_ie[] = {0x20, 0x00, 0x01, 0xC2, 0xC2};   /* 10, but no IE */
	struct onrp_sec_pdu sp;

	zassert_equal(onrp_sec_pdu_inspect(plain, sizeof(plain), &sp), -EINVAL);
	zassert_equal(onrp_sec_pdu_inspect(no_ie, sizeof(no_ie), &sp), -EBADMSG);
}

ZTEST_SUITE(mac_sec, NULL, setup, NULL, NULL, NULL);
