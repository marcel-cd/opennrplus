// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join path (doc/stack/mac.org "Join path"): an FT with MAC
 * security mode 1 takes a pledge — a PT without keys — over a join link
 * without MAC security, next to a secured child. Over the join link only
 * the CoJP endpoint passes, both ways (the data service); the FT takes
 * join.max_pledges at a time and releases one after join.pledge_time_s;
 * a plain request never touches a secured child; after the join the node
 * comes back with its keys and a new Long RD ID, secured. Joining is
 * open throughout (opened and closed: test_join_open.c).
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/net.h>

#include "scenario.h"

#define FT_ID     0x00000101U
#define SEC_ID    0x00000201U /* a joined node */
#define PLEDGE_ID 0x00000301U /* the pledge's temporary Long RD ID */
#define JOINED_ID 0x00000302U /* ... the one it got in the join */
#define BACKEND   0xFFFFFFFEU

struct side {
	struct onrp_mac mac;
	struct ind_log log;
	struct onrp_net net;
	int n;               /* SDUs delivered */
	uint32_t src;        /* of the last one */
	uint16_t ep;
	size_t len;
	uint64_t at;         /* world time of the last one */
	uint8_t data[128];
};

static struct onrp_sim w;
static struct side ft, sec, pl, pl2;
static struct onrp_mac_cfg cfg;

static const struct onrp_net_ep eps[] = {{ONRP_CVG_EP_APP}, {ONRP_CVG_EP_COJP}};

static void hook(struct ind_log *log, const struct onrp_mac_ind *ind)
{
	struct side *s = log->hook_user;
	struct onrp_net_rx rx;
	struct onrp_net_tx t;

	if (ind->type == ONRP_MAC_IND_DATA &&
	    onrp_net_on_mac_data(&s->net, &s->mac, &ind->data, &rx) == 0) {
		s->n++;
		s->src = rx.src;
		s->ep = rx.ep;
		s->at = onrp_sim_now(&w);
		s->len = MIN(rx.len, sizeof(s->data));
		memcpy(s->data, rx.data, s->len);
	}
	if (ind->type == ONRP_MAC_IND_DATA_TX) {
		(void)onrp_net_on_mac_tx(&s->net, &s->mac, &ind->data_tx, &t);
	}
}

/* A PT at (x, y): with the network's keys, or a pledge without. */
static void pt_node(struct side *s, int32_t x, int32_t y, uint32_t id, bool pledge)
{
	memset(s, 0, sizeof(*s));
	mac_attach(&w, node_at(&w, x, y), &s->mac, ONRP_MAC_ROLE_PT, id, &cfg, &s->log);
	if (pledge) {
		zassert_ok(onrp_mac_pledge_set(&s->mac, true));
	} else {
		zassert_ok(onrp_mac_keys_set(&s->mac, test_cipher_key, test_integrity_key));
	}
	zassert_ok(onrp_mac_start(&s->mac));
	onrp_net_init(&s->net, id, false, eps, ARRAY_SIZE(eps), NULL);
	s->log.hook = hook;
	s->log.hook_user = s;
}

static void world(uint64_t seed, uint8_t max_pledges, uint16_t pledge_time_s)
{
	cfg = cfg_on_carrier();
	test_fixed.mcs = 3; /* the firmware's MCS (C2) */
	cfg.join.max_pledges = max_pledges;
	cfg.join.pledge_time_s = pledge_time_s;
	world_init(&w, seed, 0);
	memset(&ft, 0, sizeof(ft));
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft.mac, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft.log);
	onrp_net_init(&ft.net, FT_ID, true, eps, ARRAY_SIZE(eps), NULL);
	ft.log.hook = hook;
	ft.log.hook_user = &ft;
	zassert_ok(onrp_mac_join_open(&ft.mac, ONRP_MAC_JOIN_UNTIL_CLOSED));
	onrp_sim_run_for(&w, MS(10));
}

static bool child(uint32_t id, struct onrp_mac_child_info *ci)
{
	for (unsigned int i = 0; onrp_mac_child_get(&ft.mac, i, ci) == 0; i++) {
		if (ci->long_id == id) {
			return true;
		}
	}
	return false;
}

static int up(struct side *s, uint16_t ep, const void *p, size_t len)
{
	return onrp_net_send(&s->net, &s->mac, BACKEND, ep, p, len);
}

static int down(uint32_t to, uint16_t ep, const void *p, size_t len)
{
	return onrp_net_send(&ft.net, &ft.mac, to, ep, p, len);
}

static int down_join(uint32_t to, const void *p, size_t len)
{
	return onrp_net_send_join(&ft.net, &ft.mac, to, p, len);
}

ZTEST(join, test_pledge_beside_a_secured_child)
{
	struct onrp_mac_child_info ci;
	uint8_t resp[80], pdu[64];
	size_t taken;

	world(71, 2, 120);
	pt_node(&sec, 0, 10, SEC_ID, false);
	pt_node(&pl, 10, 0, PLEDGE_ID, true);
	until_link(&w, &sec.mac, 8000);
	onrp_sim_run_for(&w, MS(3000));
	/* The pledge is associated, plain, and both ends know what it is. */
	zassert_equal(pl.log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1);
	zassert_true(pl.log.assoc_last[ONRP_MAC_ASSOC_ACCEPTED].pledge);
	zassert_true(child(PLEDGE_ID, &ci));
	zassert_true(ci.pledge);
	zassert_equal(ci.sec, ONRP_MAC_LINK_PLAIN);
	zassert_true(child(SEC_ID, &ci));
	zassert_false(ci.pledge);
	zassert_true(onrp_mac_link_pledge(&ft.mac, PLEDGE_ID));
	zassert_false(onrp_mac_link_pledge(&ft.mac, SEC_ID));
	zassert_true(onrp_mac_link_pledge(&pl.mac, 0));

	/* The join request goes up, on the CoJP endpoint. */
	zassert_true(up(&pl, ONRP_CVG_EP_COJP, "join request", 12) > 0);
	onrp_sim_run_for(&w, MS(2500));
	zassert_equal(ft.n, 1);
	zassert_equal(ft.src, PLEDGE_ID);
	zassert_equal(ft.ep, ONRP_CVG_EP_COJP);
	zassert_mem_equal(ft.data, "join request", 12);
	/* Anything else: refused at the pledge, and dropped at the FT when
	 * a pledge sends it all the same. */
	zassert_equal(up(&pl, ONRP_CVG_EP_APP, "data", 4), -EPERM);
	zassert_true(onrp_net_pdu_build(&pl.net, BACKEND, ONRP_CVG_EP_APP, 0, 0, 0,
					(const uint8_t *)"data", 4, 0, sizeof(pdu), pdu, sizeof(pdu),
					&taken) > 0);
	zassert_equal(onrp_mac_data_send(&pl.mac, 0, pdu, 23), -EPERM);
	zassert_true(onrp_mac_data_send_join(&pl.mac, 0, pdu, 23) > 0);
	onrp_sim_run_for(&w, MS(2500));
	zassert_equal(ft.n, 1, "not delivered");
	zassert_equal(ft.net.stats.join_only, 1);

	/* The join response comes down in segments; other endpoints not. */
	memset(resp, 'r', sizeof(resp));
	zassert_equal(down(PLEDGE_ID, ONRP_CVG_EP_APP, "data", 4), -EAGAIN, "no member has that ID");
	zassert_equal(down(PLEDGE_ID, ONRP_CVG_EP_COJP, "data", 4), -EAGAIN);
	zassert_equal(onrp_mac_data_send(&ft.mac, PLEDGE_ID, pdu, 23), -EPERM);
	zassert_equal(onrp_mac_data_send_join(&ft.mac, SEC_ID, pdu, 23), -EPERM);
	zassert_equal(down_join(SEC_ID, "data", 4), -EPERM);
	uint64_t t0 = onrp_sim_now(&w);

	zassert_true(down_join(PLEDGE_ID, resp, sizeof(resp)) > 0);
	onrp_sim_run_for(&w, MS(15000));
	zassert_equal(pl.n, 1);
	TC_PRINT("join response, 80 octets down to a mains pledge: %u ms\n",
		 (unsigned int)((pl.at - t0) / ONRP_PHY_TICKS_PER_MS));
	zassert_equal(pl.ep, ONRP_CVG_EP_COJP);
	zassert_equal(pl.len, sizeof(resp));
	zassert_mem_equal(pl.data, resp, sizeof(resp));

	/* The secured child next to it: as ever. */
	zassert_true(up(&sec, ONRP_CVG_EP_APP, "report", 6) > 0);
	zassert_true(down(SEC_ID, ONRP_CVG_EP_APP, "command", 7) > 0);
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(ft.n, 2);
	zassert_equal(ft.src, SEC_ID);
	zassert_equal(sec.n, 1);
	zassert_mem_equal(sec.data, "command", 7);
	zassert_equal(onrp_mac_stats(&ft.mac)->sec_err, 0);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(join, test_after_the_join_secured)
{
	struct onrp_mac_child_info ci;
	const struct onrp_mac_env *env;

	world(72, 2, 120);
	pt_node(&pl, 10, 0, PLEDGE_ID, true);
	onrp_sim_run_for(&w, MS(8000));
	zassert_true(child(PLEDGE_ID, &ci));
	/* It has its keys and its Long RD ID: it ends the join link ... */
	zassert_ok(onrp_mac_pt_assoc_set(&pl.mac, false));
	onrp_sim_run_for(&w, MS(3000));
	zassert_false(child(PLEDGE_ID, &ci), "the plain release ended the join link");
	/* ... and starts again as the node it is now. */
	env = pl.mac.env;
	zassert_ok(onrp_mac_stop(&pl.mac));
	zassert_ok(onrp_mac_init(&pl.mac, env, ONRP_MAC_ROLE_PT, JOINED_ID, &cfg));
	zassert_ok(onrp_mac_keys_set(&pl.mac, test_cipher_key, test_integrity_key));
	onrp_net_init(&pl.net, JOINED_ID, false, eps, ARRAY_SIZE(eps), NULL);
	zassert_ok(onrp_mac_start(&pl.mac));
	until_link(&w, &pl.mac, 10000);
	zassert_true(child(JOINED_ID, &ci));
	zassert_false(ci.pledge);
	zassert_equal(ci.sec, ONRP_MAC_LINK_HPC);
	zassert_false(onrp_mac_link_pledge(&pl.mac, 0));
	zassert_true(up(&pl, ONRP_CVG_EP_APP, "report", 6) > 0);
	zassert_true(down(JOINED_ID, ONRP_CVG_EP_APP, "command", 7) > 0);
	onrp_sim_run_for(&w, MS(5000));
	zassert_equal(ft.n, 1);
	zassert_equal(ft.src, JOINED_ID);
	zassert_equal(ft.ep, ONRP_CVG_EP_APP);
	zassert_equal(pl.n, 1);
	zassert_equal(ft.net.stats.join_only, 0);
}

ZTEST(join, test_one_pledge_at_a_time_for_a_while)
{
	struct onrp_mac_child_info ci;

	world(73, 1, 5);
	pt_node(&pl, 10, 0, PLEDGE_ID, true);
	onrp_sim_run_for(&w, MS(3500));
	zassert_true(child(PLEDGE_ID, &ci));
	/* join.max_pledges 1: the second one waits (cause 3, rejectTime). */
	pt_node(&pl2, 0, 10, PLEDGE_ID + 0x100, true);
	onrp_sim_run_for(&w, MS(3000));
	zassert_true(pl2.log.assoc[ONRP_MAC_ASSOC_REJECTED] >= 1);
	zassert_equal(pl2.log.assoc_last[ONRP_MAC_ASSOC_REJECTED].cause,
		      ONRP_MAC_REJECT_NON_SECURED);
	zassert_false(child(PLEDGE_ID + 0x100, &ci));
	/* join.pledge_time_s 5: the first one is released by the FT. */
	onrp_sim_run_for(&w, MS(6000));
	zassert_true(pl.log.assoc[ONRP_MAC_ASSOC_RELEASED] >= 1, "the FT released it");
	zassert_true(pl.log.assoc_last[ONRP_MAC_ASSOC_RELEASED].by_peer);
	zassert_false(child(PLEDGE_ID, &ci), "gone from the child table");
}

ZTEST(join, test_plain_request_cannot_take_a_secured_child)
{
	struct onrp_mac_child_info ci;

	world(74, 2, 120);
	pt_node(&sec, 0, 10, SEC_ID, false);
	until_link(&w, &sec.mac, 8000);
	/* Someone without keys claims the joined node's Long RD ID. */
	pt_node(&pl, 10, 0, SEC_ID, true);
	onrp_sim_run_for(&w, MS(4000));
	zassert_true(pl.log.assoc[ONRP_MAC_ASSOC_REJECTED] >= 1);
	zassert_equal(pl.log.assoc_last[ONRP_MAC_ASSOC_REJECTED].cause, ONRP_MAC_REJECT_NON_SECURED);
	zassert_equal(pl.log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 0);
	zassert_true(child(SEC_ID, &ci));
	zassert_false(ci.pledge);
	zassert_equal(ci.sec, ONRP_MAC_LINK_HPC, "still the secured link");
	zassert_true(up(&sec, ONRP_CVG_EP_APP, "report", 6) > 0);
	onrp_sim_run_for(&w, MS(2500));
	zassert_equal(ft.n, 1);
	zassert_equal(ft.src, SEC_ID);
}

ZTEST_SUITE(join, NULL, NULL, NULL, NULL, NULL);
