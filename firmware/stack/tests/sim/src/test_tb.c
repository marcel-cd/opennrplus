// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Transport blocks (TS 103 636-3 5.3; TS 103 636-4 5.6, 6.4.3.8, 5.9.1.2;
 * the 4.2e bench finding, doc/stack/mac.org): the radio sends and delivers
 * whole transport blocks, zeros behind a shorter payload. A sealed PDU
 * without padding has its MIC in front of the zeros and fails at the
 * receiver; padded to its block it arrives with RX length = TBS and
 * opens. The PDUs the MAC sends — beacons, Association Request and
 * Response — arrive as whole blocks ending in a Padding IE (right before
 * the MIC when sealed), and the sealed ones open.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define A_ID  0x00000301U
#define B_ID  0x00000302U
#define FT_ID 0x00000101U
#define PT_ID 0x00000201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct rec ra, rb;
static struct onrp_sec_keys keys;

/* A sealed unicast PDU from A to B (Security Info IE, Association
 * Release), with pad: padded to its block at MCS1 as tb.c does. */
static int seal(uint8_t *buf, size_t cap, bool pad)
{
	const struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_UNICAST, .reset = true, .sn = 5,
		.rx_addr = B_ID, .tx_addr = A_ID,
	};
	struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_SEC_INFO,
				    .sec_info = {.iv_type = ONRP_MAC_IV_ONE_TIME_HPC, .hpc = 77}};
	const struct onrp_sec_iv iv = {.tx_id = A_ID, .rx_id = B_ID, .hpc = 77, .psn = 5};
	struct onrp_mac_pdu_builder b;

	zassert_ok(onrp_mac_pdu_begin(&b, buf, cap - ONRP_SEC_MIC_LEN, &h));
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ASSOC_RELEASE};
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	if (pad) {
		size_t n = onrp_mac_pdu_len(&b) + ONRP_SEC_MIC_LEN;
		int tb = onrp_phy_tbs_bytes(1, (uint8_t)onrp_phy_subslots_for(1, n));

		zassert_ok(onrp_mac_pdu_add_padding(&b, (size_t)tb - n));
	}
	return onrp_sec_seal(&keys, &iv, buf, onrp_mac_pdu_len(&b), cap);
}

/* A sends pdu to B at MCS1; B's reception. */
static const struct onrp_phy_evt *a_to_b(const uint8_t *pdu, int len)
{
	world_init(&w, 1, 0);
	struct onrp_phy *a = raw_radio(&w, node_at(&w, 0, 0), &ra);
	struct onrp_phy *b = raw_radio(&w, node_at(&w, 10, 0), &rb);
	const struct onrp_phy_tx tx = {
		.start_time = MS(5), .handle = 1, .receiver_id = onrp_phy_short_id(b), .mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10), .data = pdu, .len = (uint16_t)len,
	};
	const struct onrp_phy_rx rx = {
		.start_time = MS(1), .handle = 2, .duration = (uint32_t)MS(10),
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};

	zassert_true(len > 0);
	zassert_ok(onrp_phy_rx(b, &rx));
	zassert_ok(onrp_phy_tx(a, &tx));
	onrp_sim_run_for(&w, MS(20));
	zassert_equal(rec_count(&rb, ONRP_PHY_EVT_RX), 1);
	return rec_nth(&rb, ONRP_PHY_EVT_RX, 0);
}

static int tbs_of(const struct onrp_phy_evt *e)
{
	return onrp_phy_tbs_bytes(e->rx.plcf.mcs, e->rx.plcf.subslots);
}

/* The type of the last IE in pdu[pos, len), walking the mux headers. */
static uint8_t last_ie(const uint8_t *pdu, size_t pos, size_t len)
{
	uint8_t type = 0xFF;

	while (pos < len) {
		struct onrp_mac_mux m;
		int n = onrp_mac_mux_decode(pdu + pos, len - pos, &m);

		zassert_true(n > 0 && m.mac_ext != 0, "IE at %u", (unsigned int)pos);
		type = m.type;
		pos += (size_t)n + m.len;
	}
	zassert_equal(pos, len, "IEs run past the end");
	return type;
}

static bool is_padding(uint8_t t)
{
	return t == ONRP_MAC_IE_PADDING || t == ONRP_MAC_IE_SHORT0_PADDING ||
	       t == ONRP_MAC_IE_SHORT1_PADDING;
}

ZTEST(sim_tb, test_sealed_pdu_fills_its_block)
{
	const struct onrp_sec_iv iv = {.tx_id = A_ID, .rx_id = B_ID, .hpc = 77, .psn = 5};
	uint8_t pdu[ONRP_MAC_TB_MAX], x[ONRP_PHY_RX_MAX_LEN];

	zassert_ok(onrp_sec_keys_import(&keys, test_integrity_key, test_cipher_key));

	/* Padded: 26 octets of content + 11 of padding = the TBS of 2
	 * subslots at MCS1, all of it arrives and opens. */
	int len = seal(pdu, sizeof(pdu), true);
	const struct onrp_phy_evt *e = a_to_b(pdu, len);

	zassert_equal(len, 37);
	zassert_equal(e->rx.plcf.subslots, 2);
	zassert_equal(e->rx.len, tbs_of(e));
	zassert_equal(e->rx.len, len);
	memcpy(x, e->rx.data, e->rx.len);
	zassert_equal(onrp_sec_open(&keys, &iv, x, e->rx.len), len - (int)ONRP_SEC_MIC_LEN);
	zassert_true(is_padding(last_ie(x, ONRP_MAC_HDR_LEN_UNICAST, (size_t)len - ONRP_SEC_MIC_LEN)),
		     "6.4.3.8: padding right before the MIC");

	/* Not padded (the bench bug): 26 octets sent, 37 arrive with
	 * zeros behind the MIC, which is then read from the zeros. */
	len = seal(pdu, sizeof(pdu), false);
	e = a_to_b(pdu, len);
	zassert_equal(len, 26);
	zassert_equal(e->rx.len, 37);
	for (int i = len; i < e->rx.len; i++) {
		zassert_equal(e->rx.data[i], 0, "octet %d", i);
	}
	memcpy(x, e->rx.data, e->rx.len);
	zassert_equal(onrp_sec_open(&keys, &iv, x, e->rx.len), -EBADMSG);
	memcpy(x, e->rx.data, e->rx.len);
	zassert_equal(onrp_sec_open(&keys, &iv, x, (size_t)len), len - (int)ONRP_SEC_MIC_LEN,
		      "only the length was wrong");
}

ZTEST(sim_tb, test_mac_pdus_fill_their_blocks)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	int sealed = 0, beacons = 0;

	zassert_ok(onrp_sec_keys_import(&keys, test_integrity_key, test_cipher_key));
	world_init(&w, 31, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);

	/* A raw radio overhears everything: beacons, request, response. */
	struct onrp_phy *l = raw_radio(&w, node_at(&w, 5, 5), &rb);
	const struct onrp_phy_rx rx = {
		.start_time = onrp_sim_now(&w) + MS(1), .handle = 9, .duration = (uint32_t)MS(4000),
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};

	zassert_ok(onrp_phy_rx(l, &rx));
	onrp_sim_run_for(&w, MS(10));
	mac_node_keyed(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	onrp_sim_run_for(&w, MS(4500));
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 0, "FT: %u MIC errors",
		      (unsigned int)onrp_mac_stats(&ft)->sec_err);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_equal(onrp_mac_stats(&pt)->sec_err, 0);
	zassert_equal(rb.overflow, 0);

	for (int i = 0; i < rb.n; i++) {
		const struct onrp_phy_evt *e = &rb.ev[i];
		uint8_t x[ONRP_PHY_RX_MAX_LEN];
		struct onrp_sec_pdu sp;

		if (e->type != ONRP_PHY_EVT_RX) {
			continue;
		}
		zassert_equal(e->rx.len, tbs_of(e), "RX length = TBS");
		memcpy(x, e->rx.data, e->rx.len);
		if (e->rx.plcf.type == ONRP_PHY_PLCF_TYPE_1) {
			beacons++;
			zassert_true(is_padding(last_ie(x, ONRP_MAC_HDR_LEN_BEACON, e->rx.len)));
			continue;
		}
		zassert_ok(onrp_sec_pdu_inspect(x, e->rx.len, &sp));

		const struct onrp_sec_iv iv = {.tx_id = sp.hdr.tx_addr, .rx_id = sp.hdr.rx_addr,
					       .hpc = sp.info.hpc, .psn = sp.hdr.sn};
		int n = onrp_sec_open(&keys, &iv, x, e->rx.len);

		zassert_equal(n, e->rx.len - (int)ONRP_SEC_MIC_LEN, "MIC of a sealed PDU");
		/* Its IEs end at the block's end (last_ie() checks): padded,
		 * or filled exactly (the response with its Source Routing IE,
		 * 4.5d). */
		(void)last_ie(x, ONRP_MAC_HDR_LEN_UNICAST, (size_t)n);
		sealed++;
	}
	zassert_true(beacons >= 2, "%d beacons", beacons);
	zassert_true(sealed >= 2, "request and response: %d", sealed);
}

ZTEST_SUITE(sim_tb, NULL, NULL, NULL, NULL, NULL);
