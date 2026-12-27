// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * External authorization data (EAD, RFC 9528 3.8) in the messages the
 * library receives. It sends none and knows no label. So an item that is
 * not critical is not used, but it stays part of the message: in the
 * transcript hash, and in MAC_2 / MAC_3 through their context (5.3.2,
 * 5.4.2). Padding is such an item (label 0, 3.8.1). A critical item, or a
 * field that is not items, ends the run and changes nothing else.
 *
 * The other side is the tests' own endpoint (peer.h, checked against
 * RFC 9529 in test_peer.c; the runs: two_sides.h). RFC 9529 has no trace
 * with EAD.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "edhoc/edhoc_priv.h" /* PT_MAX: the largest PLAINTEXT taken */
#include "two_sides.h"

BUILD_ASSERT(PT_MAX == 178U, "edhoc.h names this limit as a number");

/* The three octets of padding of RFC 9528 3.8.1, then an item neither
 * side knows, not critical: label 42 with a value. */
static const uint8_t ITEMS[] = {0x00, 0x41, 0xe9, 0x18, 0x2a, 0x43, 0x01, 0x02, 0x03};
/* One octet of padding and a label alone: an item's value is optional. */
static const uint8_t LABELS[] = {0x00, 0x18, 0x2a};
/* ITEMS with its second item critical: label -42. */
static const uint8_t CRITICAL[] = {0x00, 0x41, 0xe9, 0x38, 0x29, 0x43, 0x01, 0x02, 0x03};

static void *setup(void)
{
	two_sides_make();
	return NULL;
}

ZTEST(edhoc_ead, test_in_message_1_and_3)
{
	const struct peer_ead items = {ITEMS, sizeof(ITEMS)}, labels = {LABELS, sizeof(LABELS)};
	struct onrp_edhoc r;
	struct peer p;

	zassert_ok(to_responder(&r, &p, &node, &node.by_value, &items, &labels));
	same_keys(&r, &p, &node);
	zassert_ok(to_responder(&r, &p, &node, &node.by_value, &labels, &items));
	same_keys(&r, &p, &node);
	zassert_ok(to_responder(&r, &p, &node, &node.by_kid, NULL, &items));
	same_keys(&r, &p, &node);
}

ZTEST(edhoc_ead, test_in_message_2)
{
	const struct peer_ead items = {ITEMS, sizeof(ITEMS)}, labels = {LABELS, sizeof(LABELS)};
	struct onrp_edhoc i;
	struct peer p;

	zassert_ok(to_initiator(&i, &p, &net, &net.by_value, &items));
	same_keys(&i, &p, &net);
	zassert_ok(to_initiator(&i, &p, &net, &net.by_kid, &labels));
	same_keys(&i, &p, &net);
}

/* A sender that leaves its EAD out of its MAC made no MAC of what it
 * sent: refused like any other wrong MAC. */
ZTEST(edhoc_ead, test_left_out_of_the_mac)
{
	const struct peer_ead items = {ITEMS, sizeof(ITEMS), .not_in_mac = true};
	const struct peer_ead pad = {ITEMS, 1, .not_in_mac = true}; /* one octet of padding */
	struct onrp_edhoc e;
	struct peer p;

	zassert_equal(to_initiator(&e, &p, &net, &net.by_value, &items), -EPERM);
	nothing_kept(&e);
	zassert_equal(to_initiator(&e, &p, &net, &net.by_value, &pad), -EPERM);
	nothing_kept(&e);
	zassert_equal(to_responder(&e, &p, &node, &node.by_value, NULL, &items), -EPERM);
	nothing_kept(&e);
	zassert_equal(to_responder(&e, &p, &node, &node.by_value, NULL, &pad), -EPERM);
	nothing_kept(&e);
}

/* RFC 9528 3.8: a critical item that is not understood ends the run,
 * also when the MAC over it is right. */
ZTEST(edhoc_ead, test_critical_item)
{
	const struct peer_ead critical = {CRITICAL, sizeof(CRITICAL)};
	const struct peer_ead alone = {&CRITICAL[3], 2}; /* the label -42 and nothing else */
	struct onrp_edhoc e;
	struct peer p;

	zassert_equal(to_responder(&e, &p, &node, &node.by_value, &critical, NULL), -EBADMSG);
	nothing_kept(&e);
	zassert_equal(to_responder(&e, &p, &node, &node.by_value, NULL, &critical), -EBADMSG);
	nothing_kept(&e);
	zassert_equal(to_responder(&e, &p, &node, &node.by_value, NULL, &alone), -EBADMSG);
	nothing_kept(&e);
	zassert_equal(to_initiator(&e, &p, &net, &net.by_value, &critical), -EBADMSG);
	nothing_kept(&e);
	zassert_equal(to_initiator(&e, &p, &net, &net.by_value, &alone), -EBADMSG);
	nothing_kept(&e);
}

/* EAD_x = 1* (label : int, ? value : bstr): a field of another form ends
 * the run at each of the three places. */
ZTEST(edhoc_ead, test_wrong_form)
{
	static const struct {
		uint8_t p[5];
		size_t len;
	} bad[] = {
		{{0x41, 0x00}, 2},                   /* a value without a label */
		{{0x00, 0x41, 0x01, 0x41, 0x02}, 5}, /* two values after one label */
		{{0x00, 0x61, 0x61}, 3},             /* a text string as the value */
		{{0x00, 0x44, 0x01}, 3},             /* a value of 4 octets, cut after 1 */
		{{0x18}, 1},                         /* a label cut */
		{{0x00, 0xf6}, 2},                   /* null after a label */
	};
	struct onrp_edhoc e;
	struct peer p;

	for (size_t k = 0; k < ARRAY_SIZE(bad); k++) {
		const struct peer_ead ead = {bad[k].p, bad[k].len};

		zassert_equal(to_responder(&e, &p, &node, &node.by_value, &ead, NULL), -EBADMSG,
			      "EAD_1 %zu", k);
		nothing_kept(&e);
		zassert_equal(to_initiator(&e, &p, &net, &net.by_value, &ead), -EBADMSG,
			      "EAD_2 %zu", k);
		nothing_kept(&e);
		zassert_equal(to_responder(&e, &p, &node, &node.by_value, NULL, &ead), -EBADMSG,
			      "EAD_3 %zu", k);
		nothing_kept(&e);
	}
}

/* Padding of n octets (27..258): label 0 and one value. */
static struct peer_ead padding(uint8_t *buf, size_t n)
{
	buf[0] = 0x00;
	buf[1] = 0x58;
	buf[2] = (uint8_t)(n - 3U);
	memset(&buf[3], 0xe9, n - 3U);
	return (struct peer_ead){buf, n};
}

/* The most EAD a PLAINTEXT of the largest size holds, beside a credential
 * of the largest size named by a compact kid: taken, and its MAC worked
 * out. One octet more is too long a message: refused, not cut. */
ZTEST(edhoc_ead, test_largest)
{
	uint8_t buf[PT_MAX];
	struct onrp_edhoc e;
	struct peer p;
	struct peer_ead ead;

	/* PLAINTEXT_2 = C_R (1 octet), the kid (1), MAC_2 (9), EAD_2 */
	ead = padding(buf, PT_MAX - 11U);
	zassert_ok(to_initiator(&e, &p, &big, &big.by_kid, &ead));
	same_keys(&e, &p, &big);
	ead = padding(buf, PT_MAX - 10U);
	zassert_equal(to_initiator(&e, &p, &big, &big.by_kid, &ead), -EBADMSG);
	nothing_kept(&e);

	/* PLAINTEXT_3 = the kid (1 octet), MAC_3 (9), EAD_3 */
	ead = padding(buf, PT_MAX - 10U);
	zassert_ok(to_responder(&e, &p, &big, &big.by_kid, NULL, &ead));
	same_keys(&e, &p, &big);
	ead = padding(buf, PT_MAX - 9U);
	zassert_equal(to_responder(&e, &p, &big, &big.by_kid, NULL, &ead), -EBADMSG);
	nothing_kept(&e);
}

ZTEST_SUITE(edhoc_ead, NULL, setup, NULL, NULL, NULL);
