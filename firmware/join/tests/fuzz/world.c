// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* world.h */

#include <string.h>

#include <onrp/join/crypto.h>

#include "fuzz_common.h"
#include "world.h"

static bool known(const struct world_net *n, const struct onrp_jrc_node *node)
{
	return memcmp(node->eui64, n->known_eui64, sizeof(n->known_eui64)) == 0 &&
	       memcmp(node->x, n->known_x, sizeof(n->known_x)) == 0 &&
	       memcmp(node->y, n->known_y, sizeof(n->known_y)) == 0;
}

static void admit(void *user, const struct onrp_jrc_node *node, struct onrp_cojp_resp *resp)
{
	struct world_net *n = user;

	n->admits++;
	memcpy(&n->admit_osc, node->osc, sizeof(n->admit_osc));
	if (!known(n, node)) {
		resp->status = n->other;
	} else {
		n->admits_known++;
		resp->status = n->pending > 0U ? ONRP_COJP_PENDING : ONRP_COJP_OK;
		n->pending -= n->pending > 0U ? 1U : 0U;
	}
	if (resp->status == ONRP_COJP_OK) {
		memset(resp->mac_integrity_key, 0x11, sizeof(resp->mac_integrity_key));
		memset(resp->mac_cipher_key, 0x22, sizeof(resp->mac_cipher_key));
		resp->network_id = n->network_id;
		resp->long_rd_id = 0x0101U;
		resp->issued_at = 1764547200U;
		resp->report_interval_s = 300U;
	} else if (resp->status == ONRP_COJP_PENDING) {
		resp->retry_after_s = 30U;
	} else {
		strcpy(resp->reason, "another key");
	}
}

static void joined(void *user, const struct onrp_jrc_node *node, const struct onrp_oscore *osc)
{
	struct world_net *n = user;

	FUZZ_CHECK(node->osc == osc);
	FUZZ_CHECK(memcmp(&n->admit_osc, osc, sizeof(*osc)) == 0); /* admit() had the final one */
	n->joined_osc = *osc;
	n->joined_node = *node;
	n->joined_node.osc = NULL;
	n->joined++;
}

static void event(void *user, uint64_t peer, enum onrp_jrc_event ev, int err)
{
	struct world_net *n = user;

	FUZZ_CHECK((unsigned int)ev < 3U);
	n->events[ev]++;
}

void world_net_make(struct world_net *n, uint8_t kid)
{
	int len;

	memset(n, 0, sizeof(*n));
	FUZZ_CHECK(onrp_join_p256_keygen(n->sk, n->x, n->y) == 0);
	n->kid = kid;
	len = onrp_edhoc_ccs_build("jrc", &n->kid, 1, n->x, n->y, n->cred, sizeof(n->cred));
	FUZZ_CHECK(len > 0);
	n->cred_len = (size_t)len;
	n->other = ONRP_COJP_BLOCKED;
	n->network_id = 0x12345678U;
	n->cfg = (struct onrp_jrc_cfg){.sk = n->sk, .cred = n->cred, .cred_len = n->cred_len,
				       .kid = &n->kid, .kid_len = 1, .admit = admit,
				       .event = event, .joined = joined, .user = n,
				       .waiting = n->waiting, .n_waiting = ONRP_JRC_WAITING,
				       .unproven_ms = WORLD_UNPROVEN_MS,
				       .session_ms = WORLD_SESSION_MS};
	FUZZ_CHECK(onrp_jrc_init(&n->jrc, &n->cfg) == 0);
}

void world_node_make(struct world_node *d, uint8_t last_octet)
{
	static const uint8_t eui[8] = {0x12, 0x85, 0x67, 0x37, 0x87, 0x26, 0xf2, 0x00};
	int len;

	memset(d, 0, sizeof(*d));
	memcpy(d->eui64, eui, sizeof(eui));
	d->eui64[7] = last_octet;
	FUZZ_CHECK(onrp_join_p256_keygen(d->sk, d->x, d->y) == 0);
	len = onrp_edhoc_ccs_build("node", d->eui64, 8, d->x, d->y, d->cred, sizeof(d->cred));
	FUZZ_CHECK(len > 0);
	d->cred_len = (size_t)len;
	d->cfg = (struct onrp_pledge_cfg){.sk = d->sk, .cred = d->cred, .cred_len = d->cred_len,
					  .kid = d->eui64, .kid_len = 8, .hw_model = 64,
					  .reply_ms = WORLD_REPLY_MS, .attempts = WORLD_ATTEMPTS};
}

void world_net_knows(struct world_net *n, const struct world_node *d)
{
	memcpy(n->known_eui64, d->eui64, sizeof(d->eui64));
	memcpy(n->known_x, d->x, sizeof(d->x));
	memcpy(n->known_y, d->y, sizeof(d->y));
}

size_t world_carry(struct world_node *d, struct world_net *n, uint64_t via, uint64_t peer,
		   uint32_t now_ms, uint8_t *msg, size_t len, unsigned int max)
{
	uint8_t out[ONRP_COJP_MSG_MAX];
	bool to_jrc = true;

	for (unsigned int k = 0; k < max && len > 0U; k++) {
		size_t n_out = 0;

		if (to_jrc) {
			FUZZ_CHECK(onrp_jrc_rx(&n->jrc, via, peer, msg, len, now_ms, out, sizeof(out),
					       &n_out) == 0);
		} else {
			FUZZ_CHECK(onrp_pledge_rx(&d->p, msg, len, now_ms, out, sizeof(out),
						  &n_out) == 0);
		}
		FUZZ_CHECK(n_out <= sizeof(out));
		memcpy(msg, out, n_out);
		len = n_out;
		to_jrc = !to_jrc;
	}
	return len;
}

void world_join(struct world_node *d, struct world_net *n, uint64_t via, uint64_t peer,
		uint32_t now_ms)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = 0;

	FUZZ_CHECK(onrp_pledge_start(&d->p, &d->cfg, now_ms, m, sizeof(m), &len) == 0 && len > 0U);
	(void)world_carry(d, n, via, peer, now_ms, m, len, 8);
}

void world_go_on(struct world_node *d, struct world_net *n, uint64_t via, uint64_t peer,
		 uint32_t *now_ms)
{
	/* more rounds than a join has attempts and "pending" answers here */
	for (int round = 0; round < 16; round++) {
		enum onrp_pledge_state st = onrp_pledge_state(&d->p);
		uint8_t m[ONRP_COJP_MSG_MAX];
		size_t len = 0;

		if (st != ONRP_PLEDGE_EDHOC && st != ONRP_PLEDGE_JOIN && st != ONRP_PLEDGE_PENDING) {
			return;
		}
		if ((int32_t)(onrp_pledge_due(&d->p) - *now_ms) > 0) {
			*now_ms = onrp_pledge_due(&d->p);
		}
		FUZZ_CHECK(onrp_pledge_tick(&d->p, *now_ms, m, sizeof(m), &len) == 0);
		(void)world_carry(d, n, via, peer, *now_ms, m, len, 8);
	}
	FUZZ_CHECK(!"a join that never ends");
}

bool world_net_empty(const struct world_net *n)
{
	const struct onrp_edhoc *run = &n->jrc.run;

	return fuzz_all_zero(n->waiting, sizeof(n->waiting)) &&
	       fuzz_all_zero(n->jrc.s, sizeof(n->jrc.s)) &&
	       fuzz_all_zero(run->eph_sk, sizeof(run->eph_sk)) &&
	       fuzz_all_zero(run->prk_3e2m, sizeof(run->prk_3e2m)) &&
	       fuzz_all_zero(run->prk_4e3m, sizeof(run->prk_4e3m)) &&
	       fuzz_all_zero(run->prk_out, sizeof(run->prk_out));
}
