// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for MAC security mode 1 (src/mac/sec/; TS 103 636-4
 * 5.9.1). The input's first octet chooses:
 *  - even: the rest is a received PDU, opened with two key pairs. What
 *    must hold: a PDU that does not open is left as it came
 *    (onrp_sec_open_any()); one that opens seals again to the octets
 *    that came. Then the rest as a PDU of our own: sealed, it opens to
 *    what it was, and with one bit changed it does not open.
 *  - odd: the rest is a series of steps on a link's counters
 *    (mac_sec_ctr.c).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/pdu.h>
#include <onrp/mac/sec.h>

#include "fuzz_common.h"
#include "mac_sec.h"

#define PDU_MAX 1024U
#define LINK_TX 0x00000201U /* the link's Long RD IDs, for a DATA header */
#define LINK_RX 0x00000100U

static const uint8_t key_i[16] = {0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
				  0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};
static const uint8_t key_c[16] = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
				  0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F};
static struct onrp_sec_keys keys[2]; /* [0] the tests' pair, [1] another */

/* The IV the PDU implies; hpc: the link's, for a PDU that carries none. */
static bool iv_of(const uint8_t *pdu, size_t len, uint32_t hpc, struct onrp_sec_iv *iv)
{
	struct onrp_sec_pdu sp;

	if (onrp_sec_pdu_inspect(pdu, len, &sp) != 0) {
		return false;
	}
	FUZZ_CHECK(sp.hdr_len <= sp.cipher_off && sp.cipher_off <= len, "plain part past the PDU");
	return onrp_sec_iv_from_hdr(&sp.hdr, sp.sec_ie_hpc ? sp.info.hpc : hpc, LINK_TX, LINK_RX,
				    iv) == 0;
}

static void received(const uint8_t *data, size_t size)
{
	const struct onrp_sec_keys *const both[] = {&keys[1], &keys[0]};
	uint8_t pdu[PDU_MAX + ONRP_SEC_MIC_LEN];
	struct onrp_sec_iv iv;
	size_t used = 99;
	int n;

	if (!iv_of(data, size, 7, &iv)) {
		return;
	}
	memcpy(pdu, data, size);
	n = onrp_sec_open_any(both, 2, &iv, pdu, size, &used);
	if (n < 0) {
		FUZZ_CHECK(n == -EBADMSG || n == -EMSGSIZE || n == -EINVAL, "open: error %d", n);
		FUZZ_CHECK(memcmp(pdu, data, size) == 0, "a PDU that did not open was changed");
		return;
	}
	FUZZ_CHECK((size_t)n + ONRP_SEC_MIC_LEN == size && used < 2, "opened to %d of %zu", n, size);
	FUZZ_CHECK(onrp_sec_seal(both[used], &iv, pdu, (size_t)n, sizeof(pdu)) == (int)size &&
			   memcmp(pdu, data, size) == 0,
		   "opened and sealed again: other octets");
}

static void sent(const uint8_t *data, size_t size)
{
	uint8_t pdu[PDU_MAX + ONRP_SEC_MIC_LEN], plain[PDU_MAX];
	struct onrp_sec_iv iv;
	size_t bit;
	int n;

	if (size < 2 || !iv_of(data, size, 7, &iv)) {
		return;
	}
	memcpy(pdu, data, size);
	memcpy(plain, data, size);
	n = onrp_sec_seal(&keys[0], &iv, pdu, size, sizeof(pdu));
	if (n < 0) {
		FUZZ_CHECK(n == -EINVAL, "seal: error %d", n); /* S1: a beacon's IV type */
		return;
	}
	FUZZ_CHECK((size_t)n == size + ONRP_SEC_MIC_LEN, "sealed to %d of %zu", n, size);
	/* The bit to change: any behind the header type octet, the last two
	 * octets of the input say which. */
	bit = 8U + ((size_t)(data[size - 2U] << 8 | data[size - 1U]) % (((size_t)n - 1U) * 8U));
	pdu[bit / 8U] ^= (uint8_t)(1U << (bit % 8U));
	if (iv_of(pdu, (size_t)n, 7, &iv)) {
		FUZZ_CHECK(onrp_sec_open(&keys[0], &iv, pdu, (size_t)n) < 0, "opens with bit %zu changed",
			   bit);
	}
	memcpy(pdu, plain, size);
	FUZZ_CHECK(iv_of(pdu, size, 7, &iv) &&
			   onrp_sec_seal(&keys[0], &iv, pdu, size, sizeof(pdu)) == n &&
			   onrp_sec_open(&keys[0], &iv, pdu, (size_t)n) == (int)size &&
			   memcmp(pdu, plain, size) == 0,
		   "sealed and opened: not what it was");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size, 1};

	if (size < 1 || size > PDU_MAX) {
		return -1;
	}
	if ((data[0] & 1U) != 0) {
		mac_sec_counters(&in);
	} else {
		received(data + 1, size - 1U);
		sent(data + 1, size - 1U);
	}
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	const struct onrp_mac_hdr data = {.sec = ONRP_MAC_SEC_NO_IE, .type = ONRP_MAC_HDR_DATA, .sn = 9};
	const struct onrp_mac_hdr uni = {.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_UNICAST,
					 .sn = 5, .rx_addr = LINK_RX, .tx_addr = LINK_TX};
	const struct onrp_mac_ie_val si = {.type = ONRP_MAC_IE_SEC_INFO,
					   .sec_info = {.iv_type = ONRP_MAC_IV_RESYNC_HPC, .hpc = 1000}};
	const struct onrp_mac_ie_val ka = {.type = ONRP_MAC_IE_KEEP_ALIVE};
	static const uint8_t steps[] = {1, 0, 9, 0, 1,  1, 5, 0, 2,  0, 0, 0, 3,  2, 0, 0, 0,
					0, 0, 0, 1,     4, 9, 0, 0,  5, 0, 0, 0,  3, 0, 0, 0};
	/* The same from HPC 0, and from the last HPC with SN 4094: the two
	 * PDUs left, then the end. */
	static const uint8_t steps_0[] = {1, 0x80, 0, 0, 2,  2, 0, 0, 0,  1, 4, 0, 1,
					  0, 0, 0x0F, 0xFF,  1, 3, 0x0F, 0xFE,  0, 0, 0, 0,
					  3, 0, 0, 0,  5, 0, 0, 0};
	static const uint8_t steps_end[] = {1, 0xC0, 0, 0x0F, 0xFE,  1, 4, 0x0F, 0xFD,
					    2, 0, 0, 0,  0, 0, 0x0F, 0xFF,  2, 0, 0, 0,  2, 0, 0, 0,
					    0, 0, 0, 0,  1, 5, 0, 0,  3, 0, 0, 0,  6, 0, 0, 0,
					    4, 9, 0, 0,  5, 1, 2, 3,  2, 0, 0, 0};
	const uint8_t other_i[16] = {1}, other_c[16] = {2};
	struct onrp_mac_pdu_builder b;
	struct onrp_sec_iv iv;
	uint8_t out[64];

	(void)argc;
	(void)argv;
	(void)onrp_sec_keys_import(&keys[0], key_i, key_c);
	(void)onrp_sec_keys_import(&keys[1], other_i, other_c);
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	out[0] = 0;
	(void)onrp_mac_pdu_begin(&b, out + 1, sizeof(out) - 1U, &data);
	(void)onrp_mac_pdu_add(&b, &ka);
	(void)iv_of(out + 1, onrp_mac_pdu_len(&b), 7, &iv);
	fuzz_seed("data-sealed", out,
		  1U + (size_t)onrp_sec_seal(&keys[0], &iv, out + 1, onrp_mac_pdu_len(&b), 60));
	(void)onrp_mac_pdu_begin(&b, out + 1, sizeof(out) - 1U, &uni);
	(void)onrp_mac_pdu_add(&b, &si);
	(void)onrp_mac_pdu_add(&b, &ka);
	fuzz_seed("unicast-plain", out, 1U + onrp_mac_pdu_len(&b));
	(void)iv_of(out + 1, onrp_mac_pdu_len(&b), 7, &iv);
	fuzz_seed("unicast-sealed", out,
		  1U + (size_t)onrp_sec_seal(&keys[0], &iv, out + 1, onrp_mac_pdu_len(&b), 60));
	fuzz_seed("counters", steps, sizeof(steps));
	fuzz_seed("counters-from-0", steps_0, sizeof(steps_0));
	fuzz_seed("counters-to-the-end", steps_end, sizeof(steps_end));
	fuzz_seeds_done();
}
