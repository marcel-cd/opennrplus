// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the instance's state of the broadcast window
 * (<onrp/mac/win.h>), part of <onrp/mac/state.h>. The fields are
 * private.
 */

#ifndef ONRP_MAC_STATE_WIN_H_
#define ONRP_MAC_STATE_WIN_H_

#include <stdbool.h>
#include <stddef.h>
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
	bool open;            /* own || follow */
	bool own;             /* opened by onrp_mac_win_open() (the sink's stream, an update's pass) */
	bool own_all;         /* ... for every child, also later ones (else the named, win_own) */
	bool follow;          /* a router: open while its PT listens in its parent's window (M1) */
	bool all;             /* every child, also later ones: follow || own_all */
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
 * <onrp/mac/xfer.h>). */
enum onrp_mac_xfer_child {
	ONRP_MAC_XFER_NONE = 0,
	ONRP_MAC_XFER_WAIT,   /* asked for: no block yet, or others' slots still in it */
	ONRP_MAC_XFER_ADD,    /* to be told */
	ONRP_MAC_XFER_TOLD,
	ONRP_MAC_XFER_END,    /* to be told the end */
};

/* PT: its parent's transfer slot, in its frame count. */
struct onrp_mac_pt_xfer {
	bool on;
	bool stale;           /* dropped by itself: the next end restating its slot is that */
	uint8_t ul, dl;       /* its parts' first subslots */
	uint8_t len, dlen;    /* the UL part's length (its slot's part), the DL part's */
	uint32_t first;
	uint8_t miss;         /* its occurrences without an answer, in a row */
	uint32_t sent, answered;
	uint64_t on_at;       /* when it took the slot */
	uint32_t got;         /* DL TBs of the transfer (processes 1, 2) received */
};

/* FT: the update's transfer region (ft_xfer.c): where the one child
 * transferring has its slot — its UL part, the gap, a DL part as long as
 * the radio takes, the guard. Kept for the next child for a while after
 * the end, so it needs no slots moved off it. */
struct onrp_mac_ft_xg {
	bool valid;
	uint8_t ul, ulen;     /* UL part: first subslot, length (the child's part) */
	uint8_t dl, dlen;     /* DL part */
	uint64_t span;        /* the UL part to the guard after the DL part */
	uint64_t keep_until;  /* no child's slot there until then (0: none) */
};

/* FT: the transfer's DL TBs (ft_xtx.c): HARQ processes 1 and 2
 * beside the link's process 0 — one in the air while the other waits for
 * its feedback, so a TB goes in every frame. */
enum { MAC_XP_FREE = 0, MAC_XP_READY, MAC_XP_SENT };
#define ONRP_MAC_XFER_PROCS 2U

struct onrp_mac_ft_xp {
	uint8_t st;           /* MAC_XP_* */
	uint8_t ndi, tx, bad; /* bad: NACKs heard (tx counts frames it went in) */
	uint8_t mcs, epoch;
	uint16_t len, sdu;    /* the TB, the SDU in it */
	uint32_t sent_frame;
	uint32_t handle;      /* of the response that carries it */
};

/* ... the one the responder hands out (ft_resp.c), written while not
 * published. */
struct onrp_mac_ft_xr {
	uint32_t handle;
	uint16_t len, carrier;
	uint8_t mcs, tx_power;
	struct onrp_phy_harq harq;
};

struct onrp_mac_ft_xtx {
	int8_t ix;            /* the child (index), -1 none */
	struct onrp_mac_ft_xr r;
	uint32_t pub;         /* published to the responder (atomic): bit 31, bit 0 process */
	uint32_t taken;       /* the handle it handed out last (atomic) */
	uint32_t seen;
	uint32_t ctr;
	struct onrp_mac_ft_xp p[ONRP_MAC_XFER_PROCS];
	uint8_t *buf;         /* the caller's: two TBs of cap octets (onrp_mac_xfer_buf_set()) */
	uint16_t cap;
	int (*fill)(void *ctx, uint32_t child, uint8_t *sdu, size_t cap);
	void *fill_ctx;
	uint32_t tbs, acked, retx, lost; /* counters */
	uint64_t octets;      /* SDU octets acknowledged */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_STATE_WIN_H_ */
