// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A radio beside a node that sends into the node's answer window — the
 * window a node opens after an Association Request (TS 103 636-4 5.8.4,
 * 5.3.4) — in the name of the parent the node asked: Association
 * Responses with one thing wrong, and whatever PDU the test hands it. The
 * window takes one unicast PDU and ends, so each PDU costs the node one
 * request.
 */

#ifndef ONRP_TEST_SIM_ANSWER_FORGE_H_
#define ONRP_TEST_SIM_ANSWER_FORGE_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/sim.h>

enum answer_forge {
	ANSWER_PLAIN,    /* without MAC security: what a stranger without keys has */
	ANSWER_MIC,      /* sealed, one ciphered octet changed */
	ANSWER_SENDER,   /* sealed with the network's keys, from another parent's address */
	ANSWER_NO_NONCE, /* sealed with the network's keys, without the Association Nonce */
	ANSWER_KINDS,
};

#define ANSWER_OTHER_ID 0x00000777U /* the other parent's Long RD ID */

/* The radio, at (x, y) metres. */
void answer_forge_init(struct onrp_sim *w, int32_t x, int32_t y);
/* Runs until pt hands an Association Request to its radio — one beside
 * its association (it tries a better parent) or the association's own:
 * the start of the answer window that follows it, 0 if none came within
 * `ms`. */
uint64_t answer_forge_window(struct onrp_sim *w, const struct onrp_mac *pt, bool trying,
			     uint32_t ms);
/* An Association Response of the cell `ft` to pt's request, built as the
 * cell builds it — accepted, the Association Nonce of the request, the
 * slot and the counter of `c` (a parent's place for this node) — with one
 * thing wrong. Its length. */
uint16_t answer_forge_build(const struct onrp_mac *ft, const struct onrp_mac *pt,
			    const struct onrp_mac_child *c, enum answer_forge how, uint8_t *buf,
			    size_t cap);
/* pdu to pt at time t in the name of the cell `ft` (its Short RD ID, the
 * signalling MCS), on the channel pt listens on; runs the world to the
 * window's end. */
void answer_forge_send(struct onrp_sim *w, const struct onrp_mac *ft, const struct onrp_mac *pt,
		       uint64_t t, const uint8_t *pdu, uint16_t len);

/* What a PDU that is not proven must leave as it is at the node: its
 * parent, its association, its slot, what it told its parent. */
struct answer_kept {
	struct onrp_mac_alloc alloc;
	uint32_t parent, syncs, lost, assoc_ok, releases;
	uint16_t told_cell, short_id;
};

struct answer_kept answer_keep(const struct onrp_mac *pt);
/* Asserts pt is as it was at answer_keep(); `what` names the PDU. */
void answer_kept(const struct onrp_mac *pt, const struct answer_kept *k, const char *what);

#endif /* ONRP_TEST_SIM_ANSWER_FORGE_H_ */
