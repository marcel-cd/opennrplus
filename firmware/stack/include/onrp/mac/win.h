// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the broadcast window (rules R2, M1;
 * doc/stack/mac.org "Broadcast window (as built)"). Part of
 * <onrp/mac/core.h>; include that.
 *
 *  - FT: one window for its children, the DL part of one block of its
 *    grid in every frame. Each child is told by unicast Resource
 *    Allocation IE (TS 103 636-4 6.4.3.3, R1); an SDU goes into it once,
 *    with the RD Broadcasting header (6.3.3.4), no HARQ. A router's
 *    follows its parent's: open while its PT listens there.
 *  - PT: listens there in the frames its own operations leave free; an
 *    SDU of its parent comes as ONRP_MAC_IND_DATA with broadcast set. It
 *    stops on the end its parent sends, on losing its parent, and by
 *    itself after a minute without a broadcast.
 */

#ifndef ONRP_MAC_WIN_H_
#define ONRP_MAC_WIN_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_mac;

/* FT: SDUs waiting for the window. */
#define ONRP_MAC_WIN_QUEUE 4U

/* ONRP_MAC_IND_WIN_TX: an SDU of onrp_mac_win_send() went out into the
 * window (sent), or was dropped (the window closed); room: SDUs the
 * queue takes now. */
struct onrp_mac_win_tx {
	uint32_t handle;
	bool sent;
	uint8_t room;
};

/* Either role's state (onrp_mac_win_status(), onrp_node_win_status()):
 * first the FT's own window, then a PT's listening in its parent's. */
struct onrp_mac_win_status {
	/* FT */
	bool open;
	bool closing;      /* children still to be told the end */
	uint8_t block;     /* on the grid of the network's part length */
	uint8_t start;     /* its DL part: first subslot, length */
	uint8_t len;
	uint8_t mcs;       /* the lowest of its children's links when it opened */
	uint8_t told;      /* children that know it (their DL TB acknowledged) */
	uint8_t total;     /* children it is for */
	uint8_t queued;
	uint32_t sent;     /* SDUs sent (each once) */
	uint32_t skipped;  /* frames with an SDU waiting where the block was taken */
	size_t max;        /* the largest SDU, onrp_mac_win_max() */
	/* PT */
	bool listening;
	uint32_t parent;
	uint32_t rx;       /* windows opened */
	uint32_t got;      /* SDUs of its parent received in it */
};

/* FT: open the window — for every child, also the ones that come later
 * (ids NULL), or for the n children named. Opened again: the new list.
 * 0, -EINVAL not a running FT, -ENOSPC no block for it (a router whose
 * parent's window takes them). */
int onrp_mac_win_open(struct onrp_mac *mac, const uint32_t *ids, size_t n);
/* FT: close it: what waits is dropped, every child is told the end.
 * -EALREADY not open. */
int onrp_mac_win_close(struct onrp_mac *mac);
/* Either role. -EINVAL. */
int onrp_mac_win_status(const struct onrp_mac *mac, struct onrp_mac_win_status *st);
/* FT: an SDU into the window: a handle (>= 1, in ONRP_MAC_IND_WIN_TX),
 * -EAGAIN not open, -EMSGSIZE longer than onrp_mac_win_max(), -ENOBUFS
 * the queue full, -EINVAL. Nothing goes while no child knows the window. */
int onrp_mac_win_send(struct onrp_mac *mac, const uint8_t *sdu, size_t len);
/* FT: the largest SDU one window PDU carries (0: not open). */
size_t onrp_mac_win_max(const struct onrp_mac *mac);
bool onrp_mac_win_is_open(const struct onrp_mac *mac);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_WIN_H_ */
