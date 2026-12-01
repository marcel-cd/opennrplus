// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The FT's checks of an Association Request (TS 103 636-4 5.8.5, 5.9.1;
 * S1): a raw radio plays a PT and sends requests built with the codec —
 * a stale Beacon Nonce is rejected with "security error", a foreign key
 * or a changed octet is dropped (no answer, 5.9.1.2), a plain request
 * (not padded: the radio's zero tail behind it is tolerated) gets
 * "non-secured not accepted", a replayed request of a real PT is
 * dropped; a Short RD ID used by another Long RD ID is rejected and the
 * PT picks a new one (4.2.3.3).
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID    0x00000101U
#define ROGUE_ID 0x00000666U
#define PT1_ID   0x00000201U
#define PT2_ID   0x00000202U

static struct onrp_sim w;
static struct onrp_mac ft, pt1, pt2;
static struct ind_log ft_log, pt1_log, pt2_log;
static struct rec rr;
static struct onrp_sec_keys keys, other;

/* A request as a PT builds it (pt_assoc.c), padded to its transport
 * block at MCS1 (tb.c); k == NULL: plain and not padded — the radio's
 * zero fill behind it reads as padding (mux.c). */
static int craft(uint8_t *buf, size_t cap, const struct onrp_sec_keys *k, uint32_t nonce,
		 uint32_t hpc, uint16_t sn)
{
	const struct onrp_mac_hdr h = {
		.sec = k ? ONRP_MAC_SEC_WITH_IE : ONRP_MAC_SEC_NONE, .type = ONRP_MAC_HDR_UNICAST,
		.reset = true, .sn = sn, .rx_addr = FT_ID, .tx_addr = ROGUE_ID,
	};
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_val v = {.type = ONRP_MAC_IE_SEC_INFO,
				    .sec_info = {.iv_type = ONRP_MAC_IV_ONE_TIME_HPC, .hpc = hpc}};

	zassert_ok(onrp_mac_pdu_begin(&b, buf, cap - ONRP_SEC_MIC_LEN, &h));
	if (k) {
		zassert_ok(onrp_mac_pdu_add(&b, &v));
	}
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ASSOC_REQ};
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RD_CAP};
	v.rd_cap = (struct onrp_mac_rd_cap){.release = 2, .scheduled = true, .mac_security = 1,
					    .phy = {.rx_gain = 5, .max_mcs = 4, .harq_fb_delay = 2}};
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ASSOC_CTRL, .assoc_ctrl = {.cb_m = true}};
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_ACCESS_TOKEN};
	v.access_token.nonce = nonce;
	zassert_ok(onrp_mac_pdu_add(&b, &v));
	if (!k) {
		return (int)onrp_mac_pdu_len(&b);
	}

	size_t n = onrp_mac_pdu_len(&b) + ONRP_SEC_MIC_LEN;
	int tb = onrp_phy_tbs_bytes(1, (uint8_t)onrp_phy_subslots_for(1, n));

	zassert_ok(onrp_mac_pdu_add_padding(&b, (size_t)tb - n));

	const struct onrp_sec_iv iv = {.tx_id = ROGUE_ID, .rx_id = FT_ID, .hpc = hpc, .psn = sn};

	return onrp_sec_seal(k, &iv, buf, onrp_mac_pdu_len(&b), cap);
}

static struct onrp_phy *rogue;

static void setup_pledges(uint64_t seed, uint8_t max_pledges)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.join.max_pledges = max_pledges;
	world_init(&w, seed, 0);
	world_log(&w);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	zassert_ok(onrp_mac_join_open(&ft, ONRP_MAC_JOIN_UNTIL_CLOSED)); /* 4.9 */
	rogue = raw_radio(&w, node_at(&w, 10, 0), &rr);
	zassert_ok(onrp_sec_keys_import(&keys, test_integrity_key, test_cipher_key));
	zassert_ok(onrp_sec_keys_import(&other, test_cipher_key, test_integrity_key));
	onrp_sim_run_for(&w, MS(500));
}

static void setup(uint64_t seed)
{
	setup_pledges(seed, 2);
}

/* Send pdu into the next door and listen for the answer (one frame). */
static void door_send(const uint8_t *pdu, int len)
{
	struct onrp_mac_status st;

	zassert_true(len > 0);
	zassert_ok(onrp_mac_status_get(&ft, &st));

	uint32_t f = (uint32_t)((onrp_sim_now(&w) - st.frame0) / ONRP_PHY_FRAME_TICKS) + 2U;

	f = (f + 9U) / 10U * 10U; /* rach.every_frames */

	uint64_t t = st.frame0 + (uint64_t)f * ONRP_PHY_FRAME_TICKS +
		     (uint64_t)st.fmap.door_start * ONRP_PHY_SUBSLOT_TICKS;
	const struct onrp_phy_tx tx = {
		.start_time = t, .handle = 0x100 + f, .receiver_id = onrp_phy_short_id(onrp_sim_phy(&w, 0)),
		.mcs = 1, .tx_power = onrp_phy_tx_power_code(10), .data = pdu, .len = (uint16_t)len,
	};
	const struct onrp_phy_rx rx = {
		.start_time = t + 6U * ONRP_PHY_SUBSLOT_TICKS, .handle = 0x200 + f,
		.duration = 2U * ONRP_PHY_FRAME_TICKS, .mode = ONRP_PHY_RX_CONTINUOUS,
		.receiver_filter = onrp_phy_short_id(rogue),
	};

	memset(&rr, 0, sizeof(rr));
	zassert_ok(onrp_phy_tx(rogue, &tx));
	zassert_ok(onrp_phy_rx(rogue, &rx));
	onrp_sim_run_until(&w, t + 3U * ONRP_PHY_FRAME_TICKS);
}

/* The answer the rogue got, opened: its Association Response. */
static void answer(const struct onrp_sec_keys *k, struct onrp_mac_assoc_resp *resp, uint32_t *token)
{
	const struct onrp_phy_evt *e = rec_nth(&rr, ONRP_PHY_EVT_RX, 0);
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;
	struct onrp_mac_hdr h;
	uint8_t pdu[ONRP_PHY_RX_MAX_LEN];
	int len;

	zassert_not_null(e, "no answer");
	memcpy(pdu, e->rx.data, e->rx.len);
	len = e->rx.len;
	zassert_equal(e->rx.plcf.format, ONRP_PHY_FMT_NO_HARQ, "5.8.5: type 2 format 001");
	if (k != NULL) {
		struct onrp_sec_pdu sp;

		zassert_ok(onrp_sec_pdu_inspect(pdu, (size_t)len, &sp));
		zassert_equal(sp.info.iv_type, ONRP_MAC_IV_ONE_TIME_HPC);

		const struct onrp_sec_iv iv = {.tx_id = FT_ID, .rx_id = ROGUE_ID,
					       .hpc = sp.info.hpc, .psn = sp.hdr.sn};

		len = onrp_sec_open(k, &iv, pdu, (size_t)len);
		zassert_true(len > 0, "MIC of the answer");
	}
	zassert_true(onrp_mac_pdu_parse(pdu, (size_t)len, &h, &it) > 0);
	zassert_equal(h.sec, k != NULL ? ONRP_MAC_SEC_WITH_IE : ONRP_MAC_SEC_NONE);
	*token = 0;
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		if (onrp_mac_ie_parse(&ie, &v) != 0) {
			continue;
		}
		if (v.type == ONRP_MAC_IE_ASSOC_RESP) {
			*resp = v.assoc_resp;
		} else if (v.type == ONRP_MAC_IE_ACCESS_TOKEN) {
			*token = v.access_token.nonce;
		}
	}
}

ZTEST(mac_assoc_checks, test_stale_nonce_rejected)
{
	struct onrp_mac_assoc_resp r = {.accepted = true};
	uint8_t pdu[ONRP_MAC_TB_MAX];
	uint32_t token;

	setup(21);
	door_send(pdu, craft(pdu, sizeof(pdu), &keys, 0x12345678U, 0xA5A50001U, 7));
	answer(&keys, &r, &token);
	zassert_false(r.accepted);
	zassert_equal(r.reject_cause, ONRP_MAC_REJECT_SECURITY_ERROR);
	zassert_equal(token, 0xA5A50001U, "Access Token = Association Nonce (5.8.5)");
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_REJECTED], 1);
	zassert_equal(ft_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].peer_long_id, ROGUE_ID);
	zassert_equal(onrp_mac_stats(&ft)->assoc_ok, 0);

	/* The current Beacon Nonce: accepted. */
	door_send(pdu, craft(pdu, sizeof(pdu), &keys, ft.ft.nonce[0], 0xA5A50002U, 8));
	answer(&keys, &r, &token);
	zassert_true(r.accepted);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
}

ZTEST(mac_assoc_checks, test_foreign_or_tampered_dropped)
{
	uint8_t pdu[ONRP_MAC_TB_MAX];
	int len;

	setup(22);
	/* Keys swapped: another network's keys. */
	door_send(pdu, craft(pdu, sizeof(pdu), &other, ft.ft.nonce[0], 1000, 1));
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 0, "answered a foreign key");
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 1);
	/* One ciphered octet changed. */
	len = craft(pdu, sizeof(pdu), &keys, ft.ft.nonce[0], 1001, 2);
	pdu[len - 8] ^= 0x01;
	door_send(pdu, len);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 0, "answered a changed PDU");
	zassert_equal(onrp_mac_stats(&ft)->sec_err, 2);
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED] + ft_log.assoc[ONRP_MAC_ASSOC_REJECTED],
		      0);
}

ZTEST(mac_assoc_checks, test_plain_rejected)
{
	struct onrp_mac_assoc_resp r = {.accepted = true};
	uint8_t pdu[ONRP_MAC_TB_MAX];
	uint32_t token;

	/* join.max_pledges 0: no join links, S1 without exception. */
	setup_pledges(23, 0);
	door_send(pdu, craft(pdu, sizeof(pdu), NULL, ft.ft.nonce[0], 0, 3));
	answer(NULL, &r, &token);
	zassert_false(r.accepted);
	zassert_equal(r.reject_cause, ONRP_MAC_REJECT_NON_SECURED, "S1: security required");
}

ZTEST(mac_assoc_checks, test_plain_is_a_pledge)
{
	struct onrp_mac_assoc_resp r = {0};
	struct onrp_mac_child_info ci;
	uint8_t pdu[ONRP_MAC_TB_MAX];
	uint32_t token;

	/* 4.3b: with room for a pledge the plain request gets a plain
	 * accept, and the child is a join link. */
	setup(26);
	door_send(pdu, craft(pdu, sizeof(pdu), NULL, ft.ft.nonce[0], 0, 3));
	answer(NULL, &r, &token);
	zassert_true(r.accepted);
	zassert_ok(onrp_mac_child_get(&ft, 0, &ci));
	zassert_equal(ci.long_id, ROGUE_ID);
	zassert_equal(ci.sec, ONRP_MAC_LINK_PLAIN);
	zassert_true(ci.pledge);
	zassert_true(onrp_mac_link_pledge(&ft, ROGUE_ID));
	zassert_false(onrp_mac_link_pledge(&ft, ROGUE_ID + 1));
}

ZTEST(mac_assoc_checks, test_replay_dropped)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	uint8_t pdu[ONRP_PHY_RX_MAX_LEN];
	int len = 0;

	setup(24);
	/* The rogue records a real PT's request ... */
	const struct onrp_phy_rx rx = {
		.start_time = onrp_sim_now(&w) + MS(1), .handle = 9, .duration = (uint32_t)MS(4000),
		.mode = ONRP_PHY_RX_CONTINUOUS,
	};

	memset(&rr, 0, sizeof(rr));
	zassert_ok(onrp_phy_rx(rogue, &rx));
	mac_node_keyed(&w, node_at(&w, 0, 10), &pt1, ONRP_MAC_ROLE_PT, PT1_ID, &cfg, &pt1_log);
	onrp_sim_run_for(&w, MS(4500));
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	for (int i = 0; i < rr.n; i++) {
		const struct onrp_phy_evt *e = &rr.ev[i];

		if (e->type == ONRP_PHY_EVT_RX && e->rx.plcf.type == ONRP_PHY_PLCF_TYPE_2 &&
		    e->rx.plcf.transmitter_id == onrp_phy_short_id(onrp_sim_phy(&w, 2))) {
			memcpy(pdu, e->rx.data, e->rx.len);
			len = e->rx.len;
		}
	}
	zassert_true(len > 0, "request not overheard");
	/* ... and sends it again: same Long RD ID, same HPC and SN. */
	door_send(pdu, len);
	zassert_equal(onrp_mac_stats(&ft)->replay, 1);
	zassert_equal(rec_count(&rr, ONRP_PHY_EVT_RX), 0, "a replay was answered");
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
}

ZTEST(mac_assoc_checks, test_short_id_conflict)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	setup(25);
	mac_node_keyed(&w, node_at(&w, 0, 10), &pt1, ONRP_MAC_ROLE_PT, PT1_ID, &cfg, &pt1_log);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(pt1_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);

	/* PT2 starts with PT1's Short RD ID. */
	int n2 = node_at(&w, 0, 12);
	uint16_t s1 = onrp_phy_short_id(onrp_sim_phy(&w, 2));

	mac_node_keyed(&w, n2, &pt2, ONRP_MAC_ROLE_PT, PT2_ID, &cfg, &pt2_log);
	zassert_ok(onrp_phy_short_id_set(onrp_sim_phy(&w, n2), s1));
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_REJECTED], 1);
	zassert_equal(pt2_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].cause,
		      ONRP_MAC_REJECT_SHORT_ID_CONFLICT);
	zassert_equal(pt2_log.assoc_last[ONRP_MAC_ASSOC_REJECTED].reject_time_s, 0);
	zassert_not_equal(onrp_phy_short_id(onrp_sim_phy(&w, n2)), s1, "4.2.3.3: a new one");
	zassert_equal(pt2_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
}

ZTEST_SUITE(mac_assoc_checks, NULL, NULL, NULL, NULL, NULL);
