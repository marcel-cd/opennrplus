// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The gateway's send buffers shared by its far ends (net_share.c): a node
 * that does not hear the gateway any more (here: stopped, still its child
 * until forgotten) holds all but two of them, a message to the other
 * child still goes; a message that says the latest of something replaces the one still
 * waiting for that node (the CDD content, -5 C.2.3.1). On the bench of
 * 2026-12-09 a low-power node that asked for the CDD again every 5 s had
 * every buffer of the gateway, and nothing went down to any node.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/net.h>

#include "scenario.h"

#define FT_ID    0x00000101U
#define PT_ID    0x00000201U
#define OTHER_ID 0x00000202U

static struct onrp_sim w;
static struct onrp_mac ft, pt, pt2;
static struct ind_log ft_log, pt_log, pt2_log;
static struct onrp_net net;

static const struct onrp_net_ep eps[] = {{ONRP_CVG_EP_APP}, {ONRP_CVG_EP_ENVELOPE}};

static unsigned int used(void)
{
	unsigned int k = 0;

	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		k += net.tx[i].used ? 1U : 0U;
	}
	return k;
}

ZTEST(net_share, test_one_node_cannot_take_all)
{
	struct onrp_mac_cfg cfg = cfg_firmware();
	static const uint8_t a[] = "first", b[] = "second";
	int h, k;

	world_init(&w, 31, 0);
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_attach(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_power_constrained_set(&pt, true));
	zassert_ok(onrp_mac_start(&pt));
	mac_attach(&w, node_at(&w, 0, 10), &pt2, ONRP_MAC_ROLE_PT, OTHER_ID, &cfg, &pt2_log);
	zassert_ok(onrp_mac_keys_set(&pt2, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&pt2));
	onrp_net_init(&net, FT_ID, true, eps, ARRAY_SIZE(eps), NULL);
	until_link(&w, &pt, 8000);
	until_link(&w, &pt2, 8000);
	zassert_ok(onrp_mac_stop(&pt)); /* it hears the gateway no more */

	/* The latest: no second one behind the one waiting — not begun, it
	 * takes the new content; on its way already, -EBUSY (the caller
	 * sends the new one after it). */
	h = onrp_net_send_latest(&net, &ft, PT_ID, ONRP_CVG_EP_APP, a, sizeof(a));
	zassert_true(h > 0);
	int h2 = onrp_net_send_latest(&net, &ft, PT_ID, ONRP_CVG_EP_APP, b, sizeof(b));

	zassert_true(h2 == h || h2 == -EBUSY, "the same message, or busy: %d", h2);
	zassert_equal(used(), 1U, "one waits, not two");
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		const struct onrp_net_txq *q = &net.tx[i];

		if (q->used) {
			zassert_mem_equal(q->sdu, h2 == h ? b : a, h2 == h ? sizeof(b) : sizeof(a),
					  "its content");
		}
	}

	/* An empty one (no octets, no pointer) takes the place of one that
	 * has not begun: a second endpoint's, which waits behind the message
	 * above while the MAC has that. The copy must not hand memcpy() the
	 * missing pointer (net_share.c). It works all the same, so the case
	 * fails without that check only in the run with the sanitizers
	 * (make test SAN=1): that run is what guards it. */
	k = onrp_net_send_latest(&net, &ft, PT_ID, ONRP_CVG_EP_ENVELOPE, b, sizeof(b));
	zassert_true(k > 0 && k != h, "a message of its own: %d", k);
	h2 = onrp_net_send_latest(&net, &ft, PT_ID, ONRP_CVG_EP_ENVELOPE, NULL, 0);
	zassert_equal(h2, k, "the same message, not begun: %d", h2);
	zassert_equal(used(), 2U, "two wait, not three");
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		if (net.tx[i].used && (int)net.tx[i].handle == k) {
			zassert_equal(net.tx[i].len, 0, "empty now");
		}
	}

	/* All but two buffers for it (two wait already), then no more. */
	for (k = 2; onrp_net_send(&net, &ft, PT_ID, ONRP_CVG_EP_APP, a, sizeof(a)) > 0; k++) {
	}
	zassert_equal(k, (int)(ONRP_NET_TX_BUFS - 2U), "its share: %d", k);
	zassert_equal(net.stats.share_full, 1U);

	/* Another node's message still goes. */
	h = onrp_net_send(&net, &ft, OTHER_ID, ONRP_CVG_EP_APP, a, sizeof(a));
	zassert_true(h > 0, "another node: %d", h);

	/* A node's own uplink has one far end: every buffer its. */
	static struct onrp_net up;

	onrp_net_init(&up, OTHER_ID, false, eps, ARRAY_SIZE(eps), NULL);
	for (k = 0; onrp_net_send(&up, &pt2, 0xFFFFFFFEU, ONRP_CVG_EP_APP, a, sizeof(a)) > 0; k++) {
	}
	zassert_true(k > (int)(ONRP_NET_TX_BUFS / 2U), "a node's own: %d", k);
	zassert_equal(up.stats.share_full, 0U);
}

ZTEST_SUITE(net_share, NULL, NULL, NULL, NULL, NULL);
