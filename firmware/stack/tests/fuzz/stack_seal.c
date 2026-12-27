// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * fuzz_stack.c: whose a frame is (stack.h). The harness opens every
 * frame itself, with the network's keys and every counter the receiver
 * could mean: a frame that opens is a member's (its seal is valid),
 * whatever made it — the harness's own sealing or octets of the
 * network's own frames among the input; any other is a stranger's, and
 * must change nothing. A member's frame the node got before — from the
 * network itself, at any time since it started, or in this run — is a
 * recording played again: it must change nothing either.
 */

#include <string.h>

#include <onrp/mac/pdu.h>
#include <onrp/mac/sec.h>

#include "stack.h"

static struct onrp_sec_keys keys;
static uint64_t taken[STACK_FRAMES_MAX]; /* members' frames a node got in this run */
static unsigned int n_taken;

const struct onrp_sec_keys *stack_seal_keys(void)
{
	if (!keys.ready) {
		(void)onrp_sec_keys_import(&keys, stack_key_integrity, stack_key_cipher);
	}
	return &keys;
}

void stack_seal_begin(void)
{
	n_taken = 0;
}

static bool opens(const struct onrp_sec_pdu *sp, uint32_t hpc, uint32_t tx, uint32_t rx,
		  const uint8_t *pdu, uint16_t len)
{
	static uint8_t copy[ONRP_PHY_RX_MAX_LEN];
	struct onrp_sec_iv iv;

	if (onrp_sec_iv_from_hdr(&sp->hdr, hpc, tx, rx, &iv) != 0) {
		return false;
	}
	memcpy(copy, pdu, len);
	return onrp_sec_open(stack_seal_keys(), &iv, copy, len) >= 0;
}

/* With the link's counter c, or one just beside it. */
static bool opens_near(const struct onrp_sec_pdu *sp, const struct onrp_sec_rx_ctr *c, uint32_t tx,
		       uint32_t rx, const uint8_t *pdu, uint16_t len)
{
	for (uint32_t d = 0; d < 4U; d++) {
		if (opens(sp, sp->sec_ie_hpc ? sp->info.hpc : c->hpc + d - 1U, tx, rx, pdu, len)) {
			return true;
		}
	}
	return false;
}

bool stack_seal_valid(const struct onrp_mac *mac, const uint8_t *pdu, uint16_t len)
{
	struct onrp_sec_pdu sp;

	if (len > ONRP_PHY_RX_MAX_LEN || onrp_sec_pdu_inspect(pdu, len, &sp) != 0) {
		return false; /* not secured, or no PDU */
	}
	/* The header names both ends, the Security Info IE the counter. */
	if (sp.hdr.type != ONRP_MAC_HDR_DATA && sp.sec_ie_hpc) {
		return opens(&sp, sp.info.hpc, 0, 0, pdu, len);
	}
	/* Else the ends are the link's (a DATA header), the counter the
	 * link's or the broadcast window's. */
	if (mac->role != ONRP_MAC_ROLE_FT) {
		return opens_near(&sp, &mac->pt->d.rx, mac->pt->ft.long_id, mac->long_id, pdu, len) ||
		       opens_near(&sp, &mac->pt->win.rx, mac->pt->ft.long_id, mac->long_id, pdu, len);
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && opens_near(&sp, &c->d.rx, c->long_id, mac->long_id, pdu, len)) {
			return true;
		}
	}
	return false;
}

/* A node and a frame's octets as one number (FNV-1a). */
static uint64_t number(uint8_t node, const uint8_t *pdu, uint16_t len)
{
	uint64_t h = 1469598103934665603ULL ^ node;

	for (uint16_t i = 0; i < len; i++) {
		h = (h ^ pdu[i]) * 1099511628211ULL;
	}
	return h;
}

const struct sim_tx *stack_seal_frame(const struct onrp_sim_air *a)
{
	for (unsigned int i = 0; a->kind == ONRP_SIM_AIR_RX && i < SIM_MAX_TX; i++) {
		const struct sim_tx *t = &stack.w.tx[i];

		if (t->id != 0 && t->node == a->peer && t->start == a->start) {
			return t;
		}
	}
	return NULL;
}

static void on_air(void *user, const struct onrp_sim_air *a)
{
	const struct sim_tx *t = stack_seal_frame(a);

	(void)user;
	if (t != NULL) {
		stack.heard[stack.n_heard++ % STACK_HEARD] = number(a->node, t->data, t->len);
	}
}

void stack_seal_watch(void)
{
	onrp_sim_air_watch(&stack.w, on_air, NULL);
}

bool stack_seal_again(uint8_t node, const uint8_t *pdu, uint16_t len)
{
	const uint32_t heard = stack.n_heard < STACK_HEARD ? stack.n_heard : STACK_HEARD;
	const uint64_t h = number(node, pdu, len);

	for (unsigned int i = 0; i < n_taken; i++) {
		if (taken[i] == h) {
			return true;
		}
	}
	for (uint32_t i = 0; i < heard; i++) {
		if (stack.heard[i] == h) {
			return true;
		}
	}
	if (n_taken < STACK_FRAMES_MAX) {
		taken[n_taken++] = h;
	}
	return false;
}
