// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the configuration data's PDUs and its entity
 * (src/cdd/; TS 103 636-5 Annex C). The input as a Configuration Data
 * Request and as a Configuration Data Content. What must hold: a content
 * that decodes stays within what a node keeps and encodes again to one
 * that decodes to the same. Then the entity of a node gets the input on
 * both endpoints, from a stranger, from a child and from its parent: only
 * the parent's content is ever taken, and what the entity then signals
 * is what it holds.
 */

#include <errno.h>
#include <string.h>

#include <onrp/cdd.h>
#include <onrp/cvg/ep.h>

#include "fuzz_common.h"

#define SELF   0x00000201U
#define PARENT 0x00000100U
#define CHILD  0x00000305U
#define OTHER  0x00000999U

static bool same(const struct onrp_cdc *a, const struct onrp_cdc *b)
{
	if (a->valid != b->valid || a->sink != b->sink || a->seq != b->seq || a->n != b->n ||
	    a->used != b->used) {
		return false;
	}
	for (int i = 0; i < a->n; i++) {
		if (a->item[i].ep != b->item[i].ep || !onrp_cdc_item_same(a, b, a->item[i].ep)) {
			return false;
		}
	}
	return true;
}

static void sound(const struct onrp_cdc *c)
{
	size_t at = 0;

	FUZZ_CHECK(c->n <= ONRP_CDD_ITEMS_MAX && c->used <= ONRP_CDD_DATA_MAX, "more than a node keeps");
	for (int i = 0; i < c->n; i++) {
		FUZZ_CHECK(c->item[i].off == at && c->item[i].len != 0, "item %d is not behind the last", i);
		at += c->item[i].len;
		for (int k = 0; k < i; k++) {
			FUZZ_CHECK(c->item[k].ep != c->item[i].ep, "endpoint 0x%04x twice", c->item[i].ep);
		}
	}
	FUZZ_CHECK(at == c->used, "the items take %zu octets, %u counted", at, c->used);
}

static bool codec(const uint8_t *data, size_t size, struct onrp_cdc *c)
{
	static uint8_t out[ONRP_CDD_PDU_MAX], again[ONRP_CDD_PDU_MAX];
	struct onrp_cdc c2;
	uint8_t type;
	int r, n;

	r = onrp_cdd_req_decode(data, size, &type);
	FUZZ_CHECK(size >= 1 ? r == 0 && type <= 0x1FU : r == -EMSGSIZE, "request: %d", r);
	r = onrp_cdd_content_decode(data, size, c);
	if (r != 0) {
		FUZZ_CHECK(r == -EMSGSIZE || r == -EBADMSG || r == -ENOSPC, "content: error %d", r);
		return false;
	}
	FUZZ_CHECK(c->valid, "decoded, not valid");
	sound(c);
	n = onrp_cdd_content_encode(c, out, sizeof(out));
	FUZZ_CHECK(n >= (int)ONRP_CDD_META_LEN && (size_t)n <= size, "%zu octets decoded, %d encoded",
		   size, n);
	FUZZ_CHECK(onrp_cdd_content_decode(out, (size_t)n, &c2) == 0 && same(c, &c2),
		   "encoded and decoded: another content");
	FUZZ_CHECK(onrp_cdd_content_encode(&c2, again, sizeof(again)) == n &&
			   memcmp(out, again, (size_t)n) == 0,
		   "encoded twice: other octets");
	return true;
}

/* ---- The entity ------------------------------------------------------------------ */

static struct onrp_cdd ent;
static unsigned int items;

static int on_send(void *ctx, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len)
{
	struct onrp_cdc c;

	(void)ctx;
	FUZZ_CHECK(peer == PARENT || peer == CHILD || peer == OTHER, "sent to 0x%08x", (unsigned int)peer);
	if (ep == ONRP_CVG_EP_CDD_RESP) {
		FUZZ_CHECK(len <= ONRP_CDD_PDU_MAX && onrp_cdd_content_decode(pdu, len, &c) == 0 &&
				   same(&c, &ent.cdc),
			   "the content sent is not the one held");
	} else {
		FUZZ_CHECK(ep == ONRP_CVG_EP_CDD_REQ && len == 1 && peer == PARENT, "a request to a child");
	}
	return 1;
}

static void on_item(void *ctx, uint16_t ep, const uint8_t *data, size_t len)
{
	size_t held;
	const uint8_t *p = onrp_cdc_item_get(&ent.cdc, ep, &held);

	(void)ctx;
	items++;
	FUZZ_CHECK(p == data && held == len, "the item signalled for 0x%04x is not the one held", ep);
}

static int on_children(void *ctx, uint32_t *ids, int max)
{
	(void)ctx;
	(void)max;
	ids[0] = CHILD;
	return 1;
}

static void entity(const uint8_t *data, size_t size, bool decodes, const struct onrp_cdc *in)
{
	const struct onrp_cdd_port port = {.send = on_send, .item = on_item, .children = on_children};
	static const uint16_t eps[] = {ONRP_CVG_EP_CDD_REQ, ONRP_CVG_EP_CDD_RESP, ONRP_CVG_EP_OTA};
	static const uint32_t from[] = {OTHER, CHILD};
	static const uint8_t first[] = {0x00, 0x00, 0x00, 0x01, 0x00, 0x05, 0x01, 0x80, 0x06, 0x01, 0x55};
	struct onrp_cdc before;

	onrp_cdd_init(&ent, SELF, false, &port);
	onrp_cdd_parent(&ent, PARENT, PARENT, 5, 1000);
	onrp_cdd_rx(&ent, PARENT, ONRP_CVG_EP_CDD_RESP, first, sizeof(first), 1100);
	FUZZ_CHECK(ent.cdc.valid && ent.cdc.seq == 5, "the parent's first content not taken");
	before = ent.cdc;
	items = 0;
	for (size_t f = 0; f < sizeof(from) / sizeof(from[0]); f++) {
		for (size_t e = 0; e < sizeof(eps) / sizeof(eps[0]); e++) {
			onrp_cdd_rx(&ent, from[f], eps[e], data, size, 1200);
			FUZZ_CHECK(same(&ent.cdc, &before) && items == 0,
				   "content taken from 0x%08x, not the parent", (unsigned int)from[f]);
		}
	}
	onrp_cdd_rx(&ent, PARENT, ONRP_CVG_EP_CDD_REQ, data, size, 1300);
	FUZZ_CHECK(same(&ent.cdc, &before) && items == 0, "a request changed the content");
	onrp_cdd_rx(&ent, PARENT, ONRP_CVG_EP_CDD_RESP, data, size, 1400);
	if (!decodes) {
		FUZZ_CHECK(same(&ent.cdc, &before) && items == 0, "content that does not decode taken");
	} else if (in->seq == before.seq && in->sink == before.sink) {
		FUZZ_CHECK(same(&ent.cdc, &before), "the number it holds, taken again");
	} else {
		FUZZ_CHECK(same(&ent.cdc, in), "the parent's content not taken as it came");
	}
	sound(&ent.cdc);
	onrp_cdd_poll(&ent, 20000);
	FUZZ_CHECK(ent.n_owed <= ONRP_CDD_PUSH_MAX && ent.n_sent <= ONRP_CDD_PUSH_MAX, "tables past their end");
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static struct onrp_cdc c;
	bool ok;

	if (size > 2048U) {
		return -1;
	}
	ok = codec(data, size, &c);
	entity(data, size, ok, &c);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static const uint8_t ctl[] = {7, 0x12, 0x34, 0, 0, 0x40, 0, 1, 0, 0};
	static const uint8_t cfg[] = {0x08, 0x03, 0x12, 0x02, 0x08, 0x64};
	static uint8_t big[255];
	struct onrp_cdc c;
	uint8_t out[ONRP_CDD_PDU_MAX];

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	fuzz_seed("request", out, (size_t)onrp_cdd_req_encode(ONRP_CDD_REQ_COMPLETE, out, sizeof(out)));
	onrp_cdc_clear(&c);
	c.valid = true;
	c.sink = PARENT;
	c.seq = 9;
	fuzz_seed("content-empty", out, (size_t)onrp_cdd_content_encode(&c, out, sizeof(out)));
	(void)onrp_cdc_item_set(&c, ONRP_CVG_EP_OTA, ctl, sizeof(ctl));
	(void)onrp_cdc_item_set(&c, ONRP_CVG_EP_CFG, cfg, sizeof(cfg));
	fuzz_seed("content-two-items", out, (size_t)onrp_cdd_content_encode(&c, out, sizeof(out)));
	memset(big, 0x5A, sizeof(big));
	(void)onrp_cdc_item_set(&c, 0x1234, big, 240);
	fuzz_seed("content-full", out, (size_t)onrp_cdd_content_encode(&c, out, sizeof(out)));
	fuzz_seeds_done();
}
