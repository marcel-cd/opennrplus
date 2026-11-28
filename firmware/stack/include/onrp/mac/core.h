// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — instance-based, event-driven, plain C, no OS
 * (doc/architecture.md, "Functional core, thin shell").
 *
 *   inputs   onrp_mac_on_phy_evt()   every event of the instance's PHY
 *            onrp_mac_on_timer()     the timer the core asked for expired
 *            onrp_mac_start() / _stop() / _config_set()   upper layer
 *   outputs  PHY operations (env->phy), timer requests, indications
 *            and logs — all through struct onrp_mac_env, which the shell
 *            provides (Zephyr: <onrp/mac/zephyr.h>; the simulator).
 *
 * The shell calls the inputs one at a time (never concurrently, never
 * from inside an env callback) and owns the PHY's event callback.
 *
 * 4.2c behaviour (skeleton, proves the plumbing): an FT sends a
 * broadcast test PDU (PLCF type 1, Beacon header, the OpenNR+ test IE)
 * on its frame grid at the Cluster Beacon period; a PT listens and
 * reports every decoded MAC PDU upwards.
 */

#ifndef ONRP_MAC_CORE_H_
#define ONRP_MAC_CORE_H_

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/config.h>
#include <onrp/mac/hdr.h>
#include <onrp/phy.h>

#ifdef __cplusplus
extern "C" {
#endif

enum onrp_mac_role {
	ONRP_MAC_ROLE_FT, /* fixed termination point: owns the frame grid */
	ONRP_MAC_ROLE_PT, /* portable termination point */
};

enum onrp_mac_log_level {
	ONRP_MAC_LOG_ERR,
	ONRP_MAC_LOG_WRN,
	ONRP_MAC_LOG_INF,
	ONRP_MAC_LOG_DBG,
};

/* ---- Indications (to the upper layer) -------------------------------------- */

enum onrp_mac_ind_type {
	ONRP_MAC_IND_RX_PDU,  /* a decoded MAC PDU */
	ONRP_MAC_IND_TX_DONE, /* a test broadcast went out (or failed) */
};

struct onrp_mac_rx_pdu {
	uint64_t stf_time;     /* stack time of the packet's STF */
	int16_t rssi_2;        /* RSSI-2, 0.5 dBm steps */
	int16_t snr;           /* SNR, 0.25 dB steps */
	uint16_t tx_short_id;  /* PLCF Transmitter Identity */
	uint8_t plcf_type;     /* ONRP_PHY_PLCF_TYPE_* */
	struct onrp_mac_hdr hdr;
	/* The OpenNR+ test IE, if the PDU carried one (ONRP_MAC_PROP_TEST). */
	bool test;
	uint32_t test_seq;
	uint32_t test_frame;
	/* The whole MAC PDU; valid during the indication only. */
	const uint8_t *pdu;
	uint16_t len;
};

struct onrp_mac_tx_done {
	uint32_t seq;          /* test PDU sequence number */
	uint64_t start_time;   /* planned start on air */
	uint8_t result;        /* enum onrp_phy_result */
};

struct onrp_mac_ind {
	enum onrp_mac_ind_type type;
	union {
		struct onrp_mac_rx_pdu rx;
		struct onrp_mac_tx_done tx;
	};
};

/* ---- Environment (provided by the shell) ------------------------------------- */

struct onrp_mac_env {
	/* The radio; initialised by the shell, its events go to
	 * onrp_mac_on_phy_evt(). */
	struct onrp_phy *phy;
	/* Passed to every callback below. */
	void *ctx;
	/* Current stack time (the PHY's clock). */
	uint64_t (*now)(void *ctx);
	/* Call onrp_mac_on_timer() at stack time `at` (or as soon as
	 * possible after it). One timer per instance: a new start replaces
	 * the pending one. */
	void (*timer_start)(void *ctx, uint64_t at);
	void (*timer_stop)(void *ctx);
	/* 32 random bits. */
	uint32_t (*random)(void *ctx);
	/* A log line (no trailing newline). May be NULL. */
	void (*log)(void *ctx, enum onrp_mac_log_level lvl, const char *fmt, va_list ap);
	/* An indication to the upper layer; the data is valid during the
	 * call only. May be NULL. */
	void (*indicate)(void *ctx, const struct onrp_mac_ind *ind);
	/* How late the shell may run an input after the time it stands for
	 * (event delivery, timer expiry), in ticks; the core adds it to
	 * every scheduling lead. */
	uint32_t margin;
};

/* ---- Instance --------------------------------------------------------------- */

struct onrp_mac_stats {
	uint32_t tx;       /* test PDUs sent */
	uint32_t tx_err;   /* TX operations that failed */
	uint32_t rx;       /* MAC PDUs decoded */
	uint32_t rx_err;   /* packets with header or payload CRC errors */
	uint32_t rx_bad;   /* received, but not a decodable MAC PDU */
	uint32_t late;     /* frames skipped because the core ran late */
};

/* Largest test PDU the FT builds (Beacon header + test IE). */
#define ONRP_MAC_TEST_PDU_MAX 32

/* One MAC instance. Allocated by the caller; the fields are private. */
struct onrp_mac {
	const struct onrp_mac_env *env;
	struct onrp_mac_cfg cfg;
	struct onrp_mac_params par;
	enum onrp_mac_role role;
	uint32_t long_id;      /* own Long RD ID (TS 103 636-4 4.2.3.2) */
	bool running;
	uint8_t gen;           /* bumped by start / stop, part of every handle */
	struct onrp_mac_stats stats;
	struct {
		uint64_t frame0;   /* stack time of frame 0 of the grid */
		uint32_t frame;    /* frame of the next test PDU */
		uint32_t seq;      /* test PDUs scheduled */
		uint64_t tx_time;  /* start of the one in flight */
		bool tx_busy;      /* buf is with the PHY until OP_DONE */
		uint8_t buf[ONRP_MAC_TEST_PDU_MAX];
	} ft;
	struct {
		uint32_t rx_seq;   /* RX windows opened */
	} pt;
};

/* Set up an instance; cfg == NULL: the defaults. Does not touch the
 * PHY. */
int onrp_mac_init(struct onrp_mac *mac, const struct onrp_mac_env *env,
		  enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg);

/* Upper-layer requests. start: random Short RD ID (4.2.3.3), then the
 * role's behaviour; stop: cancel everything (late events are ignored). */
int onrp_mac_start(struct onrp_mac *mac);
int onrp_mac_stop(struct onrp_mac *mac);
/* Apply a new network configuration at runtime (C2); -EINVAL leaves the
 * old one in place. */
int onrp_mac_config_set(struct onrp_mac *mac, const struct onrp_mac_cfg *cfg);

/* Inputs from the shell. */
void onrp_mac_on_phy_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
void onrp_mac_on_timer(struct onrp_mac *mac);

static inline const struct onrp_mac_stats *onrp_mac_stats(const struct onrp_mac *mac)
{
	return &mac->stats;
}

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_CORE_H_ */
