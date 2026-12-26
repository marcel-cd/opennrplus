// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — data on the allocation (doc/stack/mac.org
 * "Data on the allocation"): MAC SDUs of the user plane flow 1 (TS 103
 * 636-4 Table 6.3.4-2) in the scheduled resources of the Resource
 * Allocation (5.4) with HARQ (5.5), the time correction (T2), the link
 * HPC (S1), keep-alive and loss (5.8.7). Part of <onrp/mac/core.h>;
 * include that.
 *
 *  - PT -> FT: in the PT's UL part of an occurrence; the FT answers in
 *    the DL part (n + D + 1) with a PDU it sealed in advance: ACK / NACK
 *    in its physical header, the T2 correction of an earlier uplink,
 *    and DL data if it has some.
 *  - FT -> PT: in that answer, or in the child's next listen occurrence
 *    (every listen_every-th the FT gave); the PT returns its
 *    feedback in its next UL.
 * Indications: ONRP_MAC_IND_DATA (an SDU arrived), ONRP_MAC_IND_DATA_TX
 * (an SDU was delivered — HARQ ACK — or given up).
 */

#ifndef ONRP_MAC_DATA_H_
#define ONRP_MAC_DATA_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct onrp_mac;

#define ONRP_MAC_SDU_MAX  224U /* largest SDU queued (4 subslots at MCS3: 199) */
#define ONRP_MAC_UL_QUEUE 4U   /* PT: SDUs waiting for the allocation */
#define ONRP_MAC_DL_QUEUE 8U   /* FT: SDUs waiting for their child's DL, all children */

/* ONRP_MAC_IND_DATA: a MAC SDU arrived (once per transport block, HARQ
 * duplicates and replays are not delivered). */
struct onrp_mac_data_rx {
	uint32_t peer_long_id;  /* PT: its FT; FT: the child */
	uint16_t peer_short_id;
	uint8_t flow;           /* IE type, ONRP_MAC_IE_UP_FLOW1 */
	int16_t rssi_2;         /* 0.5 dBm */
	int16_t snr;            /* 0.25 dB */
	int8_t tx_power_dbm;    /* the sender's, as its header says (PLCF, Table 6.2.1-3a) */
	uint32_t repeat_us;     /* it came by a HARQ retransmission: the time since its
				 * first transmission, µs — since that was heard here
				 * (its payload failed), else an occurrence of the link
				 * for each by its RV (5.5.1; impl.); else 0 */
	bool pledge;            /* over a join link: no MAC security, nothing in it
				 * is authenticated (onrp_mac_link_pledge()) */
	bool broadcast;         /* PT: its parent's, in the broadcast window */
	const uint8_t *sdu;     /* valid during the indication only */
	uint16_t len;
};

/* ONRP_MAC_IND_DATA_TX: what became of an onrp_mac_data_send(). */
struct onrp_mac_data_tx {
	uint32_t peer_long_id;
	uint32_t handle;        /* as returned by onrp_mac_data_send() */
	bool delivered;         /* HARQ ACK; false: given up (harq.max_retx, link gone) */
	bool flushed;           /* not delivered because the association ended (5.8.6):
				 * sending it again has no use */
	uint8_t transmissions;  /* 1 + retransmissions */
};

/* Counters (struct onrp_mac_stats.data). TB = transport block. */
struct onrp_mac_data_stats {
	uint32_t tbs;       /* TBs sent (first transmissions) */
	uint32_t acked;     /* TBs acknowledged */
	uint32_t nacked;    /* NACKs, and DL TBs without feedback */
	uint32_t retx;      /* retransmissions sent */
	uint32_t failed;    /* TBs given up after harq.max_retx: lost */
	uint32_t rx;        /* SDUs delivered */
	uint32_t dup;       /* HARQ duplicates (same NDI) not delivered again */
	uint32_t resp;      /* FT: HARQ responses sent; PT: responses received */
	uint32_t miss;      /* PT: uplinks without any response */
	uint32_t keepalive; /* PT: Keep alive IEs sent; FT: received */
	uint32_t forgotten; /* FT: children dropped after keepalive.forget_after */
	uint32_t ul_stuck;  /* PT: no uplink answered for loss.unanswered_after periods: lost */
	uint32_t t2;        /* FT: corrections measured; PT: applied */
	uint32_t late;      /* occurrences the core could not make in time */
	uint32_t win_err;   /* windows the radio refused or ended badly (conflict, late) */
	uint32_t ra_tx;     /* PT: TBs sent by random access */
	uint32_t ra_rx;     /* FT: data PDUs received in the door */
};

/* T2 and link state (struct onrp_mac_status.data). */
struct onrp_mac_data_status {
	bool link;          /* PT: link HPC set up (FT: per child) */
	bool t2_only;       /* PT: keeps its grid by T2, no Cluster Beacons */
	bool t2_valid;      /* a correction was measured / applied */
	int32_t t2_corr;    /* FT: the last correction measured (any child);
			     * PT: the last applied = its grid error at that uplink; ticks */
	int32_t t2_max;     /* PT: largest |correction| since the association */
	uint32_t t2_age_ms; /* PT: since the last correction */
	uint8_t queued;     /* SDUs waiting */
	uint8_t missed;     /* PT: responses missing in a row */
};

/* Queue an SDU for the user plane flow 1. PT: to its FT (peer ignored);
 * FT: to the child with Long RD ID `peer`. Returns a handle >= 1 (in
 * ONRP_MAC_IND_DATA_TX), -EAGAIN not associated / no such child,
 * -EPERM a join link (no MAC security: onrp_mac_link_pledge()),
 * -EMSGSIZE longer than onrp_mac_data_max(), -ENOBUFS queue full,
 * -EINVAL. */
int onrp_mac_data_send(struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu, size_t len);
/* The same over a join link, in plain text: a CoJP message, nothing else.
 * -EPERM: the link is no join link. */
int onrp_mac_data_send_join(struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu, size_t len);

/* How long an SDU queued now for `peer` (as in onrp_mac_data_send())
 * waits until its transport block has gone out, µs: to the end of its
 * part in the link's next occurrence, an occurrence more for each SDU
 * queued before it; by random access to the FT's next door
 * or, to a child that always listens, the next free block; 0 when the
 * MAC cannot tell. An estimate, for the Delay field (TS 103 636-5 5.3.4). */
uint32_t onrp_mac_data_wait_us(const struct onrp_mac *mac, uint32_t peer);

/* Largest SDU one transport block of the allocation carries at
 * radio.mcs (MCS1: 27 octets UL, 20 DL); 0 if not possible. */
size_t onrp_mac_data_max(const struct onrp_mac *mac);
/* FT: the largest SDU for one child — its link's length; PT:
 * onrp_mac_data_max(). */
size_t onrp_mac_data_max_to(const struct onrp_mac *mac, uint32_t peer);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_DATA_H_ */
