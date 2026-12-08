// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the instance's state of the broadcast window (plan
 * 7.1b, <onrp/mac/win.h>), part of <onrp/mac/state.h>. The fields are
 * private.
 */

#ifndef ONRP_MAC_STATE_WIN_H_
#define ONRP_MAC_STATE_WIN_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/sec.h>
#include <onrp/mac/state_data.h>
#include <onrp/mac/win.h>

#ifdef __cplusplus
extern "C" {
#endif

/* FT: an SDU waiting for the window. */
struct onrp_mac_win_sdu {
	bool used;
	uint32_t handle;
	uint16_t len;
	uint8_t sdu[ONRP_MAC_SDU_MAX];
};

/* FT: its window. gen names the window a child was told (a new block, a
 * new opening: told again). */
struct onrp_mac_ft_win {
	bool open;
	bool all;             /* every child, also later ones */
	uint8_t gen;
	uint8_t block, part, mcs;
	uint32_t first;       /* its first frame */
	uint32_t next;        /* the next frame an SDU may go in */
	bool tx_open;         /* a TX with the PHY ... */
	uint32_t tx_seq;
	uint32_t tx_frame;
	uint8_t tx_ix;        /* ... carrying this queue entry */
	struct onrp_sec_tx_ctr ctr; /* its broadcasts (5.9.1.3: One time HPC each) */
	uint32_t seq;         /* handles */
	uint32_t sent, skipped;
	struct onrp_mac_win_sdu q[ONRP_MAC_WIN_QUEUE];
	uint8_t buf[ONRP_MAC_TB_MAX];
};

/* PT: its parent's window, in its frame count. */
struct onrp_mac_pt_win {
	bool on;
	bool stale;           /* dropped by itself: the next end restating its slot is that */
	uint8_t start, len;
	uint32_t first;
	uint32_t next;        /* the next frame to listen in */
	uint64_t heard_at;    /* told, or its last broadcast */
	uint64_t wake;
	bool open;            /* an RX with the PHY: [t0, t1) */
	uint32_t seq;
	uint64_t t0, t1;
	struct onrp_sec_rx_ctr rx; /* its broadcasts (replay, 5.9.1.3) */
	uint32_t rx_n, got;
};

/* FT: a child's part in the window (onrp_mac_child.win). */
enum onrp_mac_win_child {
	ONRP_MAC_WIN_NONE = 0,
	ONRP_MAC_WIN_ADD,     /* to be told */
	ONRP_MAC_WIN_TOLD,
	ONRP_MAC_WIN_END,     /* to be told the end */
};

/* FT: a child's transfer slot, the update's airtime (onrp_mac_child.xfer,
 * plan 7.1c, <onrp/mac/xfer.h>). */
enum onrp_mac_xfer_child {
	ONRP_MAC_XFER_NONE = 0,
	ONRP_MAC_XFER_WAIT,   /* asked for: no block yet, or others' slots still in it */
	ONRP_MAC_XFER_ADD,    /* to be told */
	ONRP_MAC_XFER_TOLD,
	ONRP_MAC_XFER_END,    /* to be told the end */
};

/* PT: its parent's transfer slot (7.1c), in its frame count. */
struct onrp_mac_pt_xfer {
	bool on;
	bool stale;           /* dropped by itself: the next end restating its slot is that */
	uint8_t ul, dl, len;  /* its parts' first subslots, their length */
	uint32_t first;
	uint8_t miss;         /* its occurrences without an answer, in a row */
	uint32_t sent, answered;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_STATE_WIN_H_ */
