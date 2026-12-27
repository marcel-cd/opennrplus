// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for what the data service receives (src/net/net.c,
 * net_reasm.c, net_flow.c: the DLC header, the routing header, the CVG
 * PDU, Duplicate Removal and reassembly), with its state: a series of
 * MAC SDUs from a few neighbours, over their links or over join links,
 * with time moving between them. The input's first octet says whether
 * the receiver is the sink; then each SDU as one octet (who, a join
 * link, how far time moves), its length in two octets and its octets.
 *
 * What must hold after every SDU: a message delivered lies in the SDU or
 * in a reassembly buffer, no longer than the buffer, and every octet of
 * it was received; over a join link only the join's endpoint delivers;
 * the reassembly never holds more than it has room for.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/hdr.h>
#include <onrp/net.h>

#include "fuzz_common.h"

#define SELF 0x00000100U
#define STEP_MS 6000U /* the time between two SDUs: 0 to 31 of these */
#define SDU_MAX 700U  /* the longest the MAC hands over: its largest transport block */

static const uint32_t peers[] = {0x00000201U, 0x00000202U, 0x00000203U, 0x00000999U};
static const struct onrp_net_ep eps[] = {
	{ONRP_CVG_EP_APP, false}, {ONRP_CVG_EP_APP_Q1, true}, {ONRP_CVG_EP_COJP, false},
	{ONRP_CVG_EP_CDD_REQ, false}, {ONRP_CVG_EP_CDD_RESP, false}, {ONRP_CVG_EP_OTA, false},
};
static struct onrp_net net;

/* A message from the reassembly: every octet of it came in a segment. */
static void whole(const struct onrp_net_rx *rx)
{
	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		const struct onrp_net_rxq *e = &net.rx[i];

		if (rx->data != e->sdu) {
			continue;
		}
		FUZZ_CHECK(rx->len <= e->cap, "a message of %zu octets from a buffer of %u", rx->len, e->cap);
		for (size_t k = 0; k < rx->len; k++) {
			FUZZ_CHECK(((e->seen[k / 8U] >> (k % 8U)) & 1U) != 0,
				   "octet %zu of a delivered message of %zu never came", k, rx->len);
		}
		return;
	}
	fuzz_fail(__FILE__, __LINE__, "a message from neither the SDU nor a reassembly buffer");
}

static void state(void)
{
	unsigned int joins = 0;

	for (unsigned int i = 0; i < ONRP_NET_RX_BUFS; i++) {
		const struct onrp_net_rxq *e = &net.rx[i];

		if (!e->used) {
			continue;
		}
		/* Not its count of segments: that has 8 bits, is only shown (net_fmt.c)
		 * and is 0 again at the 256th segment of one message. */
		FUZZ_CHECK(e->got <= e->cap && e->total <= e->cap,
			   "reassembly %u: %u octets, total %u, room %u", i, e->got, e->total, e->cap);
		joins += e->join ? 1U : 0U;
	}
	FUZZ_CHECK(joins <= 2U, "%u messages of join links in reassembly", joins);
}

static void one(uint32_t peer, bool join, const uint8_t *pdu, size_t len, uint32_t now_ms)
{
	struct onrp_net_rx rx;
	int r = join ? onrp_net_rx_join(&net, peer, pdu, len, now_ms, &rx)
		     : onrp_net_rx(&net, peer, pdu, len, now_ms, &rx);

	FUZZ_CHECK(r == 0 || r == -EINPROGRESS || r == -ENOENT || r == -EALREADY || r == -EBADMSG ||
			   r == -EMSGSIZE || r == -ENOTSUP || r == -EHOSTUNREACH || r == -ENOBUFS ||
			   r == -EPERM,
		   "error %d", r);
	state();
	if (r != 0) {
		return;
	}
	FUZZ_CHECK(rx.peer == peer && onrp_net_ep_find(&net, rx.ep) != NULL,
		   "delivered on endpoint 0x%04x, not served", rx.ep);
	FUZZ_CHECK(!join || rx.ep == ONRP_CVG_EP_COJP, "endpoint 0x%04x over a join link", rx.ep);
	FUZZ_CHECK(rx.len <= ONRP_NET_RX_MAX, "a message of %zu octets", rx.len);
	/* Hop by hop: from the neighbour itself, to us. Else the sink takes
	 * what goes to the backend, a node what is its own or for all. */
	if (rx.route.type == ONRP_DLC_ROUTE_LOCAL_FLOOD) {
		FUZZ_CHECK(!join && rx.dst == SELF && rx.src == peer, "hop by hop from 0x%08x for 0x%08x",
			   (unsigned int)rx.src, (unsigned int)rx.dst);
	} else {
		FUZZ_CHECK(net.sink ? rx.dst == ONRP_MAC_LONG_ID_BACKEND && rx.src == peer
				    : rx.dst == SELF || rx.dst == ONRP_MAC_LONG_ID_BROADCAST,
			   "delivered from 0x%08x for 0x%08x", (unsigned int)rx.src, (unsigned int)rx.dst);
	}
	if (!fuzz_inside(pdu, len, rx.data, rx.len)) {
		whole(&rx);
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size, 0};
	uint32_t now_ms = 1000;

	if (size < 1) {
		return -1;
	}
	onrp_net_init(&net, SELF, (fuzz_u8(&in) & 1U) != 0, eps, sizeof(eps) / sizeof(eps[0]), NULL);
	while (fuzz_left(&in) >= 3U) {
		uint8_t ctl = fuzz_u8(&in);
		size_t len = fuzz_u16(&in) % (SDU_MAX + 1U);
		const uint8_t *p = fuzz_take(&in, &len);
		/* Of its exact length: one octet read past the SDU is a report. */
		uint8_t *pdu = malloc(len != 0 ? len : 1U);

		FUZZ_CHECK(pdu != NULL, "no memory");
		memcpy(pdu, p, len);
		now_ms += (uint32_t)(ctl >> 3) * STEP_MS;
		one(peers[ctl & 3U], (ctl & 4U) != 0, pdu, len, now_ms);
		free(pdu);
	}
	return 0;
}

/* ---- The first inputs: what a node's data service sends -------------------------- */

static uint8_t seed[2048];
static size_t seed_n;

/* One SDU of `from` for `dst` on ep, in PDUs of at most mac_max octets. */
static void add(uint8_t ctl, uint32_t from, bool from_sink, uint32_t dst, uint16_t ep, uint16_t sn,
		size_t len, size_t mac_max)
{
	static struct onrp_net tx;
	static uint8_t pay[1500];
	size_t off = 0, taken = 0;

	for (size_t i = 0; i < sizeof(pay); i++) {
		pay[i] = (uint8_t)(i * 7U + sn);
	}
	onrp_net_init(&tx, from, from_sink, eps, sizeof(eps) / sizeof(eps[0]), NULL);
	do {
		int n = onrp_net_pdu_build(&tx, dst, ep, sn, (uint16_t)(sn + off), 1000, pay, len, off,
					   mac_max, &seed[seed_n + 3U], sizeof(seed) - seed_n - 3U, &taken);

		FUZZ_CHECK(n > 0, "seed does not build (%d)", n);
		seed[seed_n] = ctl;
		seed[seed_n + 1U] = (uint8_t)(n >> 8);
		seed[seed_n + 2U] = (uint8_t)n;
		seed_n += 3U + (size_t)n;
		off += taken;
	} while (off < len);
}

static void seed_out(const char *name, bool sink)
{
	seed[0] = sink ? 1U : 0U;
	fuzz_seed(name, seed, seed_n);
	seed_n = 1;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	seed_n = 1;
	add(0x00, peers[0], false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP, 10, 20, 200);
	add(0x09, peers[1], false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP_Q1, 11, 30, 200);
	add(0x00, peers[0], false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP, 10, 20, 200);
	seed_out("sink-uplinks", true);
	add(0x00, peers[0], false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP, 20, 400, 100);
	seed_out("sink-segments", true);
	add(0x07, peers[3], false, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_COJP, 30, 150, 60);
	seed_out("sink-join", true);
	add(0x00, peers[0], true, SELF, ONRP_CVG_EP_APP, 40, 24, 200);
	add(0x08, peers[0], false, SELF, ONRP_CVG_EP_OTA, 41, 12, 200);
	add(0x08, peers[0], false, SELF, ONRP_CVG_EP_CDD_RESP, 42, 300, 120);
	seed_out("node-downlinks", false);
	fuzz_seeds_done();
}
