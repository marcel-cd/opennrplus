// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong internals shared by the files of the module. Not an API —
 * everything here is guarded by pp_lock.
 *
 *   pingpong.c         shared state, tybus table and actions, start / stop
 *   pingpong_cfg.c     settings: defaults, checks, power profile per role
 *   pingpong_stats.c   statistics, the run summary, number formatting
 *   pingpong_msg.c     wire messages, packet timing helpers
 *   pingpong_run.c     PHY events to the running role, retry
 *   pingpong_ping.c    pinger
 *   pingpong_pong.c    ponger
 *   pingpong_ft.c      beacon mode: FT                (pingpong_sync.h)
 *   pingpong_pt.c      beacon mode: PT                (pingpong_sync.h)
 *   pingpong_anchor.c  beacon mode: PT anchor + drift (pingpong_sync.h)
 *   *_shell.c          `pp` shell commands            (pingpong_shell.h)
 */

#ifndef PINGPONG_PRIV_H_
#define PINGPONG_PRIV_H_

#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

#include <onrp/phy.h>

#include "pingpong.h"

/* ---- Wire format ----------------------------------------------------------
 * Raw payload right after the physical header (no MAC yet). Little
 * endian. Every message starts with this header; type-specific fields
 * follow at PP_MSG_LEN, then padding up to `size`. */

#define PP_MAGIC 0xD1

enum pp_type {
	PP_PING = 1,
	PP_PONG = 2,
	PP_BEACON = 3,
	PP_UPLINK = 4,
	PP_ACK = 5,
};

struct pp_msg {
	uint8_t magic;
	uint8_t type;
	uint16_t seq;
	uint16_t size;  /* total payload bytes */
	int16_t rssi_2; /* pong / ACK: the request's RSSI-2 at the answerer (0.5 dB) */
	int16_t snr;    /* pong / ACK: the request's SNR at the answerer (0.25 dB) */
} __packed;

#define PP_MSG_LEN  sizeof(struct pp_msg)
#define PP_MAX_SIZE 700 /* largest transport block (MCS4, 4 slots) */

/* ---- Operation handles: kind(4) | session(4) | seq(24) -------------------- */

enum pp_handle_kind {
	H_PING_TX = 1,
	H_PING_RX,
	H_PONG_RX,
	H_PONG_TX,
	H_FT_BEACON,
	H_FT_RX,
	H_FT_ACK,
	H_PT_SCAN,
	H_PT_UP,
	H_PT_ACK_RX,
};

#define PP_HANDLE(kind, seq)                                                      \
	(((uint32_t)(kind) << 28) | ((uint32_t)(pp_session & 0xF) << 24) |           \
	 ((uint32_t)(seq) & 0xFFFFFF))
#define H_KIND(h)    ((h) >> 28)
#define H_SESSION(h) (((h) >> 24) & 0xF)
#define H_SEQ(h)     ((h) & 0xFFFFFF)

/* Open-ended listening (ponger, pt scan) runs in chunks of 10 s — an RX
 * duration is 32 bit ticks, max ~62 s. */
#define PP_LISTEN_TICKS (10U * 1000U * ONRP_PHY_TICKS_PER_MS)

/* ---- Shared state ------------------------------------------------------------ */

extern struct onrp_phy *pp_phy;          /* pingpong.c */
extern struct k_mutex pp_lock;
extern struct pingpong_cfg pp_cfg;       /* pingpong_cfg.c */
extern struct pingpong_stats pp_stats;
extern uint8_t pp_session;
extern uint32_t pp_count_limit;
extern atomic_t pp_role;                 /* enum pingpong_role */
extern uint8_t pp_tx_buf[PP_MAX_SIZE];   /* pingpong_msg.c */

/* ---- Messages and timing (pingpong_msg.c) ---------------------------------- */

uint64_t pp_offset_ticks(void);
/* Minimum gap between two operations in the current profile (ticks). */
uint32_t pp_gap_ticks(void);
uint32_t pp_pkt_ticks(uint8_t mcs, uint16_t size);
bool pp_lbt_on(void);
int8_t pp_lbt_threshold(void);

/* Header + padding into pp_tx_buf; type-specific fields go to
 * pp_tx_buf + PP_MSG_LEN afterwards. Returns the length (>= min_size). */
uint16_t pp_build(uint8_t type, uint16_t seq, uint16_t size, uint16_t min_size, int16_t rssi_2,
		  int16_t snr);
/* Header check and decode; false if too short (< min_len) or not ours. */
bool pp_parse(const struct onrp_phy_rx_info *rx, size_t min_len, struct pp_msg *m);

/* ---- Statistics (pingpong_stats.c) ----------------------------------------- */

const char *pp_fmt_q(char *buf, size_t len, int32_t v, int div);
const char *pp_fmt_ppm(char *buf, size_t len, int32_t ppb);
int pp_ticks_to_ns(int32_t ticks);
void pp_dev_add(int32_t dev);
/* Zero the counters, keep the role. */
void pp_stats_clear(void);
/* Log the summary of the current / last run. */
void pp_log_summary(void);

/* ---- Run control (pingpong.c, pingpong_run.c) ----------------------------- */

/* The run is over (count reached / fatal): idle + DONE. */
void pp_finish(void);
/* Retry the role's scheduling from the system work queue in `ms`. */
void pp_retry_later(uint32_t ms);
void pp_retry_cancel(void);

/* ---- Ping / pong (pingpong_ping.c, pingpong_pong.c) ------------------------ */

int pp_ping_start(void);
void pp_ping_on_evt(const struct onrp_phy_evt *evt);
void pp_ping_retry(uint64_t now);
int pp_pong_start(void);
void pp_pong_on_evt(const struct onrp_phy_evt *evt);
void pp_pong_retry(uint64_t now);

/* ---- Beacon mode (pingpong_ft.c, pingpong_pt.c) ---------------------------- */

int pp_ft_start(void);
int pp_pt_start(void);
void pp_ft_on_evt(const struct onrp_phy_evt *evt);
void pp_pt_on_evt(const struct onrp_phy_evt *evt);
void pp_ft_retry(uint64_t now);
void pp_pt_retry(uint64_t now);

#endif /* PINGPONG_PRIV_H_ */
