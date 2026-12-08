// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the update's airtime policy: a transfer slot (rule
 * O1, plan 7.1c; doc/stack/mac.org "The update's airtime"). Part of
 * <onrp/mac/core.h>; include that. Part of the stack, on every node, no
 * configuration (not C2).
 *
 *  - FT: while it serves a child the update file, the child gets an
 *    additional allocation by unicast Resource Allocation IE (TS 103
 *    636-4 6.4.3.3, R1): Allocation Type DL + UL, Add 1, Repetition 1 —
 *    the UL and DL parts of one block of its link's grid in every frame.
 *    Told and ended as the broadcast window is (7.1b): a DL TB of its own
 *    with HARQ; the end restates the child's own slot with Add 0.
 *  - PT: it sends in every such occurrence (its Block Requests, else an
 *    empty PDU, so the FT's answer can carry a block) and listens for the
 *    answer in its DL part; its own slot takes a frame both have. It
 *    drops the slot on the end, on losing its parent, and after
 *    MAC_XFER_MISS answers missed in a row.
 */

#ifndef ONRP_MAC_XFER_H_
#define ONRP_MAC_XFER_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_mac;

/* Children with a transfer slot at once, FT (the update serves as many). */
#define ONRP_MAC_XFER_MAX 3U

struct onrp_mac_xfer_status {
	/* FT */
	uint8_t open;      /* children given one (told or not) */
	uint8_t told;      /* ... that know it */
	uint8_t waiting;   /* ... still waiting for a free block */
	/* PT */
	bool on;
	uint8_t ul, dl, len; /* its parts: first subslots, length */
	uint32_t sent;     /* occurrences it sent in */
	uint32_t answered; /* ... and heard the answer of */
};

/* FT: a transfer slot for the child (its Long RD ID) in a free block,
 * told once others' slots in it moved away (T3 c). 0, -EBUSY no block free
 * for one now, -ENOENT no such child (or one without a slot of its own),
 * -EALREADY it has one, -ENOSPC ONRP_MAC_XFER_MAX already, -EINVAL not a
 * running FT. */
int onrp_mac_xfer_open(struct onrp_mac *mac, uint32_t child);
/* FT: its end (told by unicast). -ENOENT it has none. */
int onrp_mac_xfer_close(struct onrp_mac *mac, uint32_t child);
/* Either role. -EINVAL. */
int onrp_mac_xfer_status(const struct onrp_mac *mac, struct onrp_mac_xfer_status *st);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_XFER_H_ */
