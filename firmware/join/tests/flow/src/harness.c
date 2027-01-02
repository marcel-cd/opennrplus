// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include <string.h>

#include <zephyr/ztest.h>

#include "harness.h"

size_t carried[8];

static void admit(void *user, const struct onrp_jrc_node *node, struct onrp_cojp_resp *resp)
{
	struct net *n = user;
	enum onrp_cojp_status st = n->calls < n->n_verdict ? n->verdict[n->calls] : ONRP_COJP_OK;

	n->calls++;
	n->last = *node;
	n->admit_osc = *node->osc;
	resp->status = st;
	if (st == ONRP_COJP_OK) {
		memset(resp->mac_integrity_key, 0x11, sizeof(resp->mac_integrity_key));
		memset(resp->mac_cipher_key, 0x22, sizeof(resp->mac_cipher_key));
		resp->network_id = 0x12345678U;
		resp->long_rd_id = 0x0101U;
		resp->issued_at = 1764547200U;
		resp->report_interval_s = 300U;
	} else if (st == ONRP_COJP_PENDING) {
		resp->retry_after_s = n->retry_after_s != 0U ? n->retry_after_s : 30U;
	} else {
		strcpy(resp->reason, "another key");
	}
}

static void joined(void *user, const struct onrp_jrc_node *node, const struct onrp_oscore *osc)
{
	struct net *n = user;

	zassert_mem_equal(node->osc, osc, sizeof(*osc));
	zassert_mem_equal(&n->admit_osc, osc, sizeof(*osc), "admit() had the final context");
	n->joined_osc = *osc;
	n->joined++;
}

static void event(void *user, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	struct net *n = user;

	ARG_UNUSED(peer);
	ARG_UNUSED(err);
	n->events[ev]++;
}

void make_net(struct net *n)
{
	int len;

	memset(n, 0, sizeof(*n));
	zassert_ok(onrp_join_p256_keygen(n->sk, n->x, n->y));
	n->kid = 0x4A;
	len = onrp_edhoc_ccs_build("jrc", &n->kid, 1, n->x, n->y, n->cred, sizeof(n->cred));
	zassert_true(len > 0);
	n->cred_len = (size_t)len;
	n->cfg = (struct onrp_jrc_cfg){.sk = n->sk, .cred = n->cred, .cred_len = n->cred_len,
				       .kid = &n->kid, .kid_len = 1, .admit = admit,
				       .event = event, .joined = joined, .user = n,
				       .waiting = n->waiting, .n_waiting = ONRP_JRC_WAITING,
				       .unproven_ms = UNPROVEN_MS, .session_ms = SESSION_MS};
	zassert_ok(onrp_jrc_init(&n->jrc, &n->cfg));
}

void make_node(struct node *d, uint8_t last_octet)
{
	static const uint8_t eui[8] = {0x12, 0x85, 0x67, 0x37, 0x87, 0x26, 0xf2, 0x00};
	char subject[17];
	int len;

	memset(d, 0, sizeof(*d));
	memcpy(d->eui64, eui, sizeof(eui));
	d->eui64[7] = last_octet;
	for (int i = 0; i < 8; i++) {
		static const char hex[] = "0123456789abcdef";

		subject[2 * i] = hex[d->eui64[i] >> 4];
		subject[2 * i + 1] = hex[d->eui64[i] & 0x0F];
	}
	subject[16] = '\0';
	zassert_ok(onrp_join_p256_keygen(d->sk, d->x, d->y));
	len = onrp_edhoc_ccs_build(subject, d->eui64, 8, d->x, d->y, d->cred, sizeof(d->cred));
	zassert_true(len > 0);
	d->cred_len = (size_t)len;
	d->cfg = (struct onrp_pledge_cfg){.sk = d->sk, .cred = d->cred, .cred_len = d->cred_len,
					  .kid = d->eui64, .kid_len = 8, .hw_model = 64,
					  .reply_ms = REPLY_MS, .attempts = ATTEMPTS};
}

unsigned int carry(struct node *d, struct net *n, uint64_t peer, uint32_t now_ms,
		   const uint8_t *msg, size_t len, uint32_t drop)
{
	uint8_t a[ONRP_COJP_MSG_MAX], b[ONRP_COJP_MSG_MAX];
	size_t la = len, lb;
	bool to_jrc = true;
	unsigned int k = 0;

	memset(carried, 0, sizeof(carried));
	memcpy(a, msg, len);
	while (la > 0U && (drop & (1U << k)) == 0U) {
		if (k < ARRAY_SIZE(carried)) {
			carried[k] = la;
		}
		k++;
		if (to_jrc) {
			zassert_ok(onrp_jrc_rx(&n->jrc, n->via, peer, a, la, now_ms, b, sizeof(b),
					       &lb));
		} else {
			zassert_ok(onrp_pledge_rx(&d->p, a, la, now_ms, b, sizeof(b), &lb));
		}
		memcpy(a, b, lb);
		la = lb;
		to_jrc = !to_jrc;
	}
	return k;
}

unsigned int join(struct node *d, struct net *n, uint64_t peer, uint32_t now_ms, uint32_t drop)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	zassert_ok(onrp_pledge_start(&d->p, &d->cfg, now_ms, m, sizeof(m), &len));
	zassert_true(len > 0U);
	return carry(d, n, peer, now_ms, m, len, drop);
}
