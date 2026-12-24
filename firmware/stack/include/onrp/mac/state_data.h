// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the instance's state for data on the allocation
 *, part of <onrp/mac/state.h>. The fields are private: use
 * <onrp/mac/core.h> and <onrp/mac/data.h>.
 */

#ifndef ONRP_MAC_STATE_DATA_H_
#define ONRP_MAC_STATE_DATA_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/data.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/sec.h>
#include <onrp/phy/plcf.h>
#include <onrp/phy/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A MAC PDU as sent fills its transport block (TS 103 636-4 5.6,
 * 6.4.3.8; src/mac/core/tb.c): the buffers hold the whole block of a
 * link's part — 256 octets: a part of 5 subslots at MCS2 is 205
 * — and no more than the PHY delivers (ONRP_PHY_RX_MAX_LEN), so the
 * peer receives it whole. The update's longer TBs have buffers of
 * their own (<onrp/mac/xfer.h>). */
#define ONRP_MAC_TB_MAX                                                                           \
	((unsigned int)(ONRP_PHY_RX_MAX_LEN < 256 ? ONRP_PHY_RX_MAX_LEN : 256))
#define ONRP_MAC_UL_HIST    4U   /* PT: uplinks a T2 correction may name */

/* HARQ RX per process (5.5.2): NDI and MAC SN of the TB accepted last. */
struct onrp_mac_harq_rx {
	uint8_t ndi, valid;     /* bit p: process p */
	uint16_t sn[8];
	/* Process 0: a block heard whose payload failed — the STF of the
	 * first such transmission and the block's NDI; 0 none (data_wait.c:
	 * the time its retransmissions took). */
	uint64_t first;
	uint8_t first_ndi;
};

/* A queued SDU; FT: also the DL transport block built from it. */
struct onrp_mac_sdu_q {
	bool used;
	bool built;             /* FT: tb holds the sealed DL TB */
	uint8_t epoch;          /* FT: link security epoch tb was sealed in */
	uint32_t handle;
	uint32_t peer;          /* FT: the child's Long RD ID */
	uint16_t len;
	uint16_t tb_len;
	uint8_t tb_mcs;         /* FT: the MCS tb was built for */
	/* FT: no SDU, the window's IE only: no indication; the IE it
	 * carries (enum onrp_mac_win_child, ADD or END), for which window,
	 * and the frame its SFN counts from. */
	bool ctl;
	uint8_t win, win_gen;
	bool xk;                /* ... the transfer slot's IE, not the window's */
	uint32_t win_ref;
	uint8_t sdu[ONRP_MAC_SDU_MAX];
	uint8_t tb[ONRP_MAC_TB_MAX];
};

/* Link adaptation, one end of a link (la.c): the MCS its data
 * goes out with, between the signalling MCS and radio.mcs. */
struct onrp_mac_la {
	uint8_t mcs;       /* the MCS of the next new transport block */
	uint8_t peer_cqi;  /* the peer's last CQI (Table 6.2.2-3 code), 0: none yet */
	uint8_t good;      /* blocks in a row delivered at their first transmission */
	uint8_t hold;      /* blocks to go before the next step up, after a failure */
	bool burnt;        /* a block failed on this link: up one step at a time */
	bool heard;        /* snr_q2 holds */
	int16_t snr_q2;    /* the peer's signal here, smoothed (0.25 dB) */
};

/* What a control answer's Cluster Beacon IE is for (ft_word.c). */
enum onrp_mac_resp_cb {
	ONRP_MAC_RESP_CB_NONE = 0,
	ONRP_MAC_RESP_CB_MOVE,   /* the cell's next channel (F1) */
	ONRP_MAC_RESP_CB_PERIOD, /* its Cluster Beacon period (S1) */
};

/* FT: one response prepared for the HARQ fast path (onrp/phy/harq.h). */
struct onrp_mac_resp {
	uint32_t handle;
	uint16_t len;
	uint16_t carrier;
	uint8_t mcs, tx_power;  /* PLCF codes */
	uint8_t hdr;            /* enum onrp_phy_hdr */
	uint8_t dl_ix;          /* DL queue entry it carries, 0xFF none */
	uint8_t cb;             /* its Cluster Beacon IE: enum onrp_mac_resp_cb */
	struct onrp_phy_harq harq;
	uint8_t buf[ONRP_MAC_TB_MAX];
};

/* FT: what its control answers say of the cell (S1, ft_word.c). */
struct onrp_mac_ft_word {
	struct onrp_mac_route_info route; /* ... with the CDC's number (C1) */
	uint8_t joining;        /* enum onrp_mac_joining */
	uint8_t cb_period;      /* its Cluster Beacon period: the code */
};

/* FT: a child's data state. pub / taken are shared with the HARQ
 * responder (interrupt context) and accessed atomically: pub = bit 31
 * valid, bit 16 which resp[], bits 0-15 the child's Short RD ID;
 * taken = handle of the response it handed out last. */
struct onrp_mac_child_data {
	/* FT, rekey (K2): 1 + the Key Index the child sealed its
	 * last PDU with, 0 none; the FT seals to it with that pair while it
	 * holds it, so a node that has not got the next pair yet still hears
	 * its gateway (its Parameter Update) after the switch (impl.). */
	uint8_t key_pref;
	uint32_t pub;
	uint32_t taken;
	struct onrp_mac_resp resp[2];
	struct onrp_mac_ft_word word; /* what the control answer built last says */
	uint32_t seen;          /* taken already accounted for */
	uint32_t resp_ctr;
	/* Occurrences */
	uint32_t next_occ;      /* next occurrence frame not handled yet */
	uint32_t old_occ;       /* ... of the old slot while it moves */
	uint32_t move_ref;      /* the frame the next answer goes in (its SFN) */
	uint32_t move_first;    /* ... a move: the new slot's first occurrence it names */
	bool ul_old;            /* the UL window open is the old slot's */
	bool ul_x;              /* ... its transfer slot's */
	uint32_t x_occ;         /* the transfer slot's next occurrence not handled yet */
	uint32_t x_heard;       /* ... the frame it was heard there last */
	uint8_t bad;            /* uplinks in a row that failed or came again (5.4.3) */
	uint8_t mv_told;        /* answers that named the cell's next channel (F1) */
	uint8_t cb_tell;        /* control answers still to name the beacon period (S1) ... */
	bool cb_new;            /* ... and the next beacon: not only at the link's start */
	struct onrp_mac_la la;  /* the DL's MCS to this child (link adaptation) */
	uint32_t cqi_pub;       /* its UL's CQI for the HARQ responder (atomic) */
	uint32_t ul_frame;      /* frame of the UL window with the PHY */
	uint64_t resp_at;       /* ... its block's DL part: the HARQ answer's time */
	uint32_t ul_seq;
	bool ul_open;
	uint32_t dl_busy;       /* frame whose DL part a release took */
	uint32_t dlo_seq;
	bool dlo_open;          /* a DL occurrence TX with the PHY */
	struct onrp_mac_harq_rx ul_rx; /* its UL TBs accepted */
	/* T2: the last uplink decoded */
	bool t2_valid;
	uint16_t t2_sn;
	uint8_t t2_rv;
	int32_t t2_corr;
	/* Link security (S1) */
	struct onrp_sec_rx_ctr rx; /* the child's PDUs */
	bool link;              /* link HPC set up by its Resynchronizing HPC */
	bool hpc_req;           /* ask it again (One time HPC with HPC request) */
	bool held;              /* it said "memory full": its SDUs wait here (H1) */
	uint8_t epoch;          /* bumped when the link HPC changes */
	/* DL HARQ TX (one process, impl.) */
	uint8_t dl_ix;          /* DL queue entry in flight, 0xFF none */
	uint8_t dl_state;       /* data_priv.h MAC_DL_* */
	uint8_t dl_ndi, dl_tx;  /* dl_tx: transmissions of the TB so far */
	/* Its transfer slot: the FT skipped an occurrence since the TB
	 * went (its feedback may have been there); transmissions of the TB
	 * that follow from that, no failure of the link. */
	bool dl_skip;
	uint8_t dl_free;
	/* Off the allocation: the TB went in a random access response
	 * or to a child that listens; its feedback is due by dl_at. */
	bool dl_ra;
	bool dl_utx;            /* such a TX is with the PHY ... */
	uint32_t dl_utx_seq;    /* ... this one */
	uint64_t dl_at;
	uint64_t dl_try;        /* a child that listens: send its TB then; 0 = nothing */
	/* ... tries that found no free block, tries that failed (its build,
	 * the radio's TX slots), the last failure's error (mac status). */
	uint16_t dl_noblock, dl_fails;
	int16_t dl_err;
};

/* PT: one recent uplink (T2: a correction names it by SN and RV). */
struct onrp_mac_ul_hist {
	bool valid;
	uint16_t sn;
	uint8_t rv;
	uint32_t frame;         /* our frame count */
	uint8_t ul;             /* its first subslot: its slot's or its transfer slot's */
	uint64_t t;             /* when it went out (our time) */
	uint32_t anchor_frame;  /* the grid it was planned on: its base ... */
	bool anchor_t2;         /* ... came from T2 (else from a beacon) */
	int32_t drift_ppb;      /* ... and its drift */
};

/* PT: data on its allocation. */
struct onrp_mac_pt_data {
	/* Occurrence */
	uint32_t occ_frame;
	uint64_t occ_t;         /* its UL start (our time) */
	uint64_t occ_wake;      /* 0 = none planned */
	bool occ_ul;            /* the UL of this occurrence went to the PHY */
	bool occ_rx;            /* its DL window is with the PHY */
	bool occ_heard;         /* the FT sent something in it */
	bool occ_fb;            /* ... with feedback for our UL */
	bool occ_x;             /* ... in its transfer slot */
	uint32_t ul_seq, dl_seq;
	/* UL HARQ TX (process 0, impl.) */
	struct onrp_mac_sdu_q q[ONRP_MAC_UL_QUEUE];
	bool tb;                /* a TB built, not yet acknowledged */
	uint8_t tb_q;           /* queue entry it carries, 0xFF none */
	bool tb_resync;         /* it carries our Resynchronizing HPC */
	bool tb_ka;             /* it carries a Keep alive IE */
	bool tb_rel;            /* it carries our Association Release */
	bool release;           /* release on the allocation (5.8.6) */
	uint8_t rel_cause;
	uint32_t tb_hpc;
	uint16_t tb_sn;
	uint16_t tb_len;
	uint8_t tb_mcs;         /* the MCS tb_buf was built for */
	struct onrp_mac_la la;  /* the UL's MCS (link adaptation) */
	uint8_t ndi, rv_ix;     /* rv_ix: transmissions so far */
	bool ra_tb;             /* the TB goes by random access */
	uint64_t ra_hold;       /* ... not again before then (a TB failed to build) */
	uint8_t tb_buf[ONRP_MAC_TB_MAX];
	bool rv_zero;           /* format 6 feedback: the next one with RV 0 (5.5.2) */
	/* DL HARQ RX: feedback for the FT's process in our next UL */
	bool fb_pending, fb_ack;
	bool fb_sent;           /* ... it went in this occurrence's UL (again if unanswered) */
	bool held;              /* its FT said "memory full": SDUs wait (H1) */
	bool mem_told, tb_mem;  /* our own memory as the FT last heard it, as the TB says (H1) */
	uint8_t fb_process;
	struct onrp_mac_harq_rx dl_rx; /* the FT's DL TBs accepted */
	/* Link security (S1) */
	struct onrp_sec_rx_ctr rx; /* the FT's PDUs */
	bool link;              /* the FT acknowledged our Resynchronizing HPC */
	bool resync;            /* send one (again) */
	/* Keep-alive (5.8.7), loss */
	uint16_t ul_period_s;   /* UL_PERIOD: the FT's ULPeriod (binding, 6.4.3.18) */
	uint32_t ka_frame;      /* KeepAlivePeriod expiry, in the FT's frames (drift-free) */
	uint8_t missed;         /* responses missing in a row */
	uint64_t miss_at;       /* the first of them (loss, pt_harq.c) */
	bool hello;             /* a keep-alive at its next occurrence: a new slot */
	uint32_t moved_frame;   /* ... taken in this frame */
	/* Its parent's sealed word (S1, pt_word.c): */
	bool vouched;           /* it gave its route sealed on this link: beacons only hint */
	bool join_said;         /* it said sealed whether joining is open (J2) */
	bool cb_said;           /* ... its Cluster Beacon period */
	uint8_t hint;           /* a beacon says something else: control answers to ask for */
	/* T2 */
	struct onrp_mac_ul_hist hist[ONRP_MAC_UL_HIST];
	uint8_t hist_ix;
	bool anchor_t2;         /* the grid's base is a T2 anchor */
	bool t2_only;           /* not following the Cluster Beacons */
	bool t2_valid;
	uint32_t t2_frame;      /* the uplink whose correction came last */
	uint64_t t2_at;         /* when (fallback after t2.fallback_after UL periods) */
	int32_t t2_corr, t2_max;
	/* Always listening: the RX between the PT's other operations. */
	uint64_t occ_lo;        /* the planned occurrence starts then (its guard) */
	bool lis_open;
	uint32_t lis_seq;
	uint64_t lis_end;
	uint64_t lis_wake;      /* try to open one then; 0 = not needed */
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_STATE_DATA_H_ */
