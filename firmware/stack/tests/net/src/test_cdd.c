// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * CDD, TS 103 636-5 V2.2.1 Annex C (<onrp/cdd.h>): the CDC's items, the
 * Configuration Data Request and Content PDUs (Figures C.3.1-1, C.3.2-1,
 * C.3.2-2) by hand, and the entity between a sink, a router and a leaf
 * wired directly (C.2.1 - C.2.3).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/cdd.h>
#include <onrp/cvg/ep.h>

ZTEST(cdd, test_items_and_pdus)
{
	static struct onrp_cdc c, d;
	uint8_t b[ONRP_CDD_PDU_MAX];
	size_t len;
	uint8_t type;

	onrp_cdc_clear(&c);
	zassert_ok(onrp_cdc_item_set(&c, 0x8007, (const uint8_t[]){1, 2, 3}, 3));
	zassert_ok(onrp_cdc_item_set(&c, 0x1C6E, (const uint8_t[]){9}, 1));
	zassert_ok(onrp_cdc_item_set(&c, 0x8007, (const uint8_t[]){4, 5}, 2)); /* replaced */
	zassert_equal(c.n, 2);
	zassert_equal(c.used, 3);
	zassert_equal(onrp_cdc_item_set(&c, 1, b, 256), -EINVAL);
	zassert_equal(onrp_cdc_item_set(&c, 1, b, ONRP_CDD_DATA_MAX - 2U), -ENOSPC);
	c.valid = true;
	c.sink = 0x00000100;
	c.seq = 7;
	/* C.3.2: Reserved | Type, Sink Addr, number, count, then EP (2),
	 * Length (1), Payload — in the order set. */
	zassert_equal(onrp_cdd_content_encode(&c, b, sizeof(b)), 7 + 4 + 5);
	zassert_mem_equal(b, ((uint8_t[]){0, 0, 0, 1, 0, 7, 2, 0x1C, 0x6E, 1, 9, 0x80, 0x07, 2, 4,
					  5}),
			  16);
	zassert_ok(onrp_cdd_content_decode(b, 16, &d));
	zassert_true(d.valid);
	zassert_equal(d.seq, 7);
	zassert_mem_equal(onrp_cdc_item_get(&d, 0x8007, &len), ((uint8_t[]){4, 5}), 2);
	zassert_equal(len, 2);
	zassert_true(onrp_cdc_item_same(&c, &d, 0x8007));
	zassert_equal(onrp_cdd_content_decode(b, 15, &d), -EMSGSIZE);
	b[0] = 0x01; /* Table C.3.2-2: reserved */
	zassert_equal(onrp_cdd_content_decode(b, 16, &d), -EBADMSG);
	/* C.3.1: one octet, Type in its last five bits. */
	zassert_equal(onrp_cdd_req_encode(ONRP_CDD_REQ_COMPLETE, b, 1), 1);
	zassert_equal(b[0], 0);
	zassert_ok(onrp_cdd_req_decode((const uint8_t[]){0xE0}, 1, &type));
	zassert_equal(type, ONRP_CDD_REQ_COMPLETE); /* reserved bits ignored */
	zassert_equal(onrp_cdc_item_set(&c, 0x8007, NULL, 0), 0); /* removed */
	zassert_is_null(onrp_cdc_item_get(&c, 0x8007, &len));
}

/* Three entities: node 0 the sink, 1 a router (its child), 2 a leaf (1's
 * child). A PDU sent goes into a mailbox; deliver() hands them on. */
static struct onrp_cdd ent[3];
static uint8_t seq_of[3];
static int items[3];
static struct {
	int from, to;
	uint16_t ep;
	uint8_t pdu[ONRP_CDD_PDU_MAX];
	size_t len;
} box[16];
static int n_box;

static int idx(uint32_t id)
{
	return (int)id - 1;
}

static int send_ret = 1; /* what send() returns: 1 taken */

static int send(void *ctx, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len)
{
	if (send_ret != 1) {
		return send_ret;
	}
	box[n_box].from = (int)(intptr_t)ctx;
	box[n_box].to = idx(peer);
	box[n_box].ep = ep;
	memcpy(box[n_box].pdu, pdu, len);
	box[n_box].len = len;
	n_box++;
	return 1;
}

static void announce(void *ctx, uint8_t seq)
{
	seq_of[(int)(intptr_t)ctx] = seq;
}

static void item(void *ctx, uint16_t ep, const uint8_t *data, size_t len)
{
	items[(int)(intptr_t)ctx]++;
}

static int children(void *ctx, uint32_t *ids, int max)
{
	int i = (int)(intptr_t)ctx;

	if (i == 2 || max < 1) {
		return 0;
	}
	ids[0] = (uint32_t)i + 2U; /* 0 -> 1, 1 -> 2 (Long RD IDs 1..3) */
	return 1;
}

/* The PDU in the mailbox's first place, handed on. */
static struct {
	int from, to;
	uint16_t ep;
	uint8_t pdu[ONRP_CDD_PDU_MAX];
	size_t len;
} held;

static void deliver_one(void)
{
	held.from = box[0].from;
	held.to = box[0].to;
	held.ep = box[0].ep;
	held.len = box[0].len;
	memcpy(held.pdu, box[0].pdu, held.len);
	onrp_cdd_rx(&ent[held.to], (uint32_t)held.from + 1U, held.ep, held.pdu, held.len, 0);
}

ZTEST(cdd, test_three_nodes)
{
	const uint8_t ctl[] = {1, 2, 3, 4, 5, 6, 7, 1, 0, 0};

	for (int i = 0; i < 3; i++) {
		const struct onrp_cdd_port p = {.send = send, .announce = announce, .item = item,
						.children = children, .ctx = (void *)(intptr_t)i};

		onrp_cdd_init(&ent[i], (uint32_t)i + 1U, i == 0, &p);
		items[i] = 0;
		seq_of[i] = 0;
	}
	n_box = 0;
	/* The sink sets the update's control: number 1, announced, owed to its child. */
	zassert_ok(onrp_cdd_set(&ent[0], ONRP_CVG_EP_OTA, ctl, sizeof(ctl)));
	zassert_equal(seq_of[0], 1);
	zassert_equal(onrp_cdd_set(&ent[1], ONRP_CVG_EP_OTA, ctl, 1), -EPERM);
	/* The router has none yet and hears its parent's beacon: it asks
	 * (C.2.2.1); the sink answers (C.2.2.2, C.2.3.2) — with what it owed
	 * its child anyway (C.2.3.1). */
	onrp_cdd_parent(&ent[1], 1, 1, seq_of[0], 0);
	zassert_equal(n_box, 1);
	zassert_equal(box[0].ep, ONRP_CVG_EP_CDD_REQ);
	zassert_equal(box[0].to, 0);
	n_box = 0;
	onrp_cdd_rx(&ent[0], 2, ONRP_CVG_EP_CDD_REQ, (const uint8_t[]){0}, 1, 0);
	zassert_equal(n_box, 1);
	zassert_equal(box[0].ep, ONRP_CVG_EP_CDD_RESP);
	zassert_equal(box[0].to, 1);
	n_box = 0;
	deliver_one();
	zassert_true(ent[1].cdc.valid);
	zassert_equal(seq_of[1], 1, "the router's beacons announce it (C.2.1.1)");
	zassert_equal(items[1], 1, "its entity told (C.2.3.3)");
	/* The router owes it to its child unasked (C.2.3.1); the leaf takes it
	 * from its parent only. */
	onrp_cdd_poll(&ent[1], 0);
	zassert_equal(n_box, 1);
	zassert_equal(box[0].to, 2);
	onrp_cdd_rx(&ent[2], 3, ONRP_CVG_EP_CDD_RESP, box[0].pdu, box[0].len, 0);
	zassert_false(ent[2].cdc.valid, "not from its parent");
	onrp_cdd_parent(&ent[2], 2, 1, 1, 0); /* asks: none stored */
	n_box = 0;
	onrp_cdd_rx(&ent[2], 2, ONRP_CVG_EP_CDD_RESP, box[0].pdu, box[0].len, 0);
	zassert_true(ent[2].cdc.valid);
	zassert_equal(items[2], 1);
	/* The same number again: nothing to ask, nothing signalled. */
	onrp_cdd_parent(&ent[2], 2, 1, 1, 0);
	zassert_equal(n_box, 0);
	zassert_equal(onrp_cdd_due_ms(&ent[2], 0), 0);
}

/* The sink's content to its child: sent again when it was not delivered —
 * reported so, or gone without a report — never when it was; to a child
 * that comes at once; owed still while there is no way to it yet. On the
 * bench of 2026-12-09 a push lost while a node that sleeps (no beacons)
 * associated again left it without the update's control for good. */
static int handle_next;
static bool waits;

static int send_h(void *ctx, uint32_t peer, uint16_t ep, const uint8_t *pdu, size_t len)
{
	int r = send(ctx, peer, ep, pdu, len);

	return r == 1 ? ++handle_next : r;
}

static bool pending(void *ctx, int handle)
{
	(void)ctx;
	(void)handle;
	return waits;
}

ZTEST(cdd, test_sent_again_when_lost)
{
	const uint8_t ctl[] = {1, 2, 3, 4, 5, 6, 7, 1, 0, 0};
	const struct onrp_cdd_port p = {.send = send_h, .announce = announce, .item = item,
					.children = children, .pending = pending,
					.ctx = (void *)(intptr_t)0};

	onrp_cdd_init(&ent[0], 1, true, &p);
	n_box = 0;
	send_ret = 1;
	handle_next = 0;
	waits = true;
	zassert_ok(onrp_cdd_set(&ent[0], ONRP_CVG_EP_OTA, ctl, sizeof(ctl)));
	onrp_cdd_poll(&ent[0], 0);
	zassert_equal(n_box, 1, "pushed at once");

	/* Reported not delivered: again. */
	onrp_cdd_sent(&ent[0], 1, false);
	onrp_cdd_poll(&ent[0], 1000);
	zassert_equal(n_box, 2);

	/* Gone without a report: again at the next look. */
	waits = false;
	onrp_cdd_poll(&ent[0], 7000);
	onrp_cdd_poll(&ent[0], 7001);
	zassert_equal(n_box, 3);

	/* Delivered: nothing more, however long. */
	waits = true;
	onrp_cdd_sent(&ent[0], 3, true);
	onrp_cdd_poll(&ent[0], 900000);
	zassert_equal(n_box, 3);
	zassert_equal(onrp_cdd_due_ms(&ent[0], 900000), 0);

	/* A child that comes gets it at once. */
	onrp_cdd_child_came(&ent[0], 3);
	onrp_cdd_poll(&ent[0], 900001);
	zassert_equal(n_box, 4);
	zassert_equal(box[3].to, 2);
	onrp_cdd_sent(&ent[0], 4, true);

	/* No way to it yet: owed still, sent once there is. */
	send_ret = -EAGAIN;
	onrp_cdd_child_came(&ent[0], 3);
	onrp_cdd_poll(&ent[0], 900002);
	zassert_equal(ent[0].n_owed, 1, "owed still");
	send_ret = 1;
	onrp_cdd_poll(&ent[0], 900003);
	zassert_equal(n_box, 5);
	zassert_equal(ent[0].n_owed, 0);
	onrp_cdd_sent(&ent[0], 5, true);
}

/* New content while the old is on its way to a child (the data service:
 * -EBUSY): the new one goes once the old is done — delivered or not. On
 * the bench of 2026-12-09 the install's control stayed behind the
 * download's, and a node that sleeps (no beacons, no ask) never got it. */
ZTEST(cdd, test_newer_after_the_one_on_its_way)
{
	const uint8_t dl[] = {1, 2, 3, 4, 5, 6, 7, 1, 0, 0};
	const uint8_t in[] = {1, 2, 3, 4, 5, 6, 7, 2, 0, 0};
	const struct onrp_cdd_port p = {.send = send_h, .announce = announce, .item = item,
					.children = children, .pending = pending,
					.ctx = (void *)(intptr_t)0};

	onrp_cdd_init(&ent[0], 1, true, &p);
	n_box = 0;
	send_ret = 1;
	handle_next = 0;
	waits = true;
	zassert_ok(onrp_cdd_set(&ent[0], ONRP_CVG_EP_OTA, dl, sizeof(dl)));
	onrp_cdd_poll(&ent[0], 0);
	zassert_equal(n_box, 1, "the download's control on its way");

	send_ret = -EBUSY;
	zassert_ok(onrp_cdd_set(&ent[0], ONRP_CVG_EP_OTA, in, sizeof(in)));
	onrp_cdd_poll(&ent[0], 100);
	zassert_equal(n_box, 1);
	zassert_equal(ent[0].n_owed, 1, "the install's owed still");

	send_ret = 1;
	onrp_cdd_sent(&ent[0], 1, true); /* the old one arrived */
	onrp_cdd_poll(&ent[0], 300);
	zassert_equal(n_box, 2, "the install's after it");
	zassert_equal(ent[0].n_owed, 0);
}

ZTEST_SUITE(cdd, NULL, NULL, NULL, NULL, NULL);
