// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internals of the MAC core, shared by its files. Not an API.
 *
 *   core.c        instance, upper-layer requests, input dispatch, timing
 *   status.c      status, state names, log lines of indications
 *   chan.c        candidate channels, scan classification and choice
 *   ft.c          FT: frame grid, beacon schedule, TX
 *   ft_scan.c     FT: the background scan (RSSI-1 per channel), its result
 *   ft_beacon.c   FT: Network / Cluster Beacon PDUs
 *   beacon_rx.c   decoding received MAC PDUs and beacons
 *   pt.c          PT: search, windows, events
 *   pt_select.c   PT: FTs seen, the choice (A1)
 *   pt_grid.c     PT: the FT's frame grid (anchor, drift, prediction)
 */

#ifndef ONRP_MAC_CORE_PRIV_H_
#define ONRP_MAC_CORE_PRIV_H_

#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/msg.h>

/* ---- Operation handles: kind(4) | generation(4) | sequence(24) ------------- */

enum mac_handle_kind {
	MAC_H_FT_TX = 1,
	MAC_H_PT_RX = 2,
	MAC_H_FT_SCAN = 3,
};

#define MAC_HANDLE(mac, kind, seq)                                                 \
	(((uint32_t)(kind) << 28) | ((uint32_t)((mac)->gen & 0xFU) << 24) |          \
	 ((uint32_t)(seq) & 0xFFFFFFU))
#define MAC_H_KIND(h) ((h) >> 28)
#define MAC_H_GEN(h)  (((h) >> 24) & 0xFU)
#define MAC_H_SEQ(h)  ((h) & 0xFFFFFFU)

/* Band 1 values (TS 103 636-4 7.2 / 7.3). */
#define MAC_RSSI_THRESHOLD_MIN_DBM (-85)  /* free at or below */
#define MAC_SCAN_STATUS_VALID_MS   300000U /* scanStatusValid */

/* ---- core.c ------------------------------------------------------------------ */

void mac_log(const struct onrp_mac *mac, enum onrp_mac_log_level lvl, const char *fmt, ...)
#if defined(__GNUC__)
	__attribute__((format(printf, 3, 4)))
#endif
	;
void mac_indicate(const struct onrp_mac *mac, const struct onrp_mac_ind *ind);

/* Earliest start of an `op` scheduled now (stack time `now`): the
 * radio's lead or gap in its current profile, whichever is longer, plus
 * the shell's margin. */
uint64_t mac_earliest(const struct onrp_mac *mac, uint64_t now, enum onrp_phy_op op);
/* How far ahead of an operation the core wakes up to schedule it. */
uint64_t mac_wake_ahead(const struct onrp_mac *mac, enum onrp_phy_op op);
uint64_t mac_now(const struct onrp_mac *mac);

/* ---- chan.c ------------------------------------------------------------------- */

/* Candidate channels: band 1 from the radio's capabilities, every second
 * carrier from its lowest (TS 103 636-2 5.4: no overlap), starting
 * at index `first` (rotation). Without band information: `fallback`.
 * Returns the count. */
int mac_chan_candidates(const struct onrp_phy_caps *caps, uint16_t fallback, uint32_t first,
			uint16_t *out, int max);
/* RSSI_THRESHOLD_MAX for a carrier (TS 103 636-4 7.2, band 1). */
int8_t mac_chan_thr_max(const struct onrp_phy_caps *caps, uint16_t carrier);
/* Classify RSSI-1 values into free / possible / busy (5.1.2 step 3). */
void mac_chan_classify(struct onrp_mac_chan *ch, const int8_t *v, int n, int8_t thr_max);
/* The channel to pick (5.1.2 step 5), or -1 if none was measured. */
int mac_chan_select(const struct onrp_mac_chan *ch, int n);

/* ---- ft.c, ft_scan.c, ft_beacon.c ------------------------------------------------- */

void mac_ft_start(struct onrp_mac *mac, uint64_t now);
/* The channel is known: set up the grid, start beaconing. */
void mac_ft_begin(struct onrp_mac *mac, uint64_t now);
/* ONRP_MAC_IND_CHANNEL for mac->ft.carrier (ch: its scan result). */
void mac_ft_channel_indicate(struct onrp_mac *mac, const struct onrp_mac_chan *ch);
void mac_ft_on_timer(struct onrp_mac *mac);
void mac_ft_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);
/* The scan chose `ix` of mac->ft.chan (initial scan: start beaconing). */
void mac_ft_scan_done(struct onrp_mac *mac, int ix, uint64_t now);
uint64_t mac_ft_frame_time(const struct onrp_mac *mac, uint32_t frame);
/* First frame starting at or after `t` in which a one-frame measurement
 * does not touch a beacon (that frame and the next one carry none). */
uint32_t mac_ft_quiet_frame(const struct onrp_mac *mac, uint64_t t);

void mac_ft_scan_start(struct onrp_mac *mac, uint64_t now, bool rescan);
void mac_ft_scan_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* The beacon of `kind` for `frame` into buf, with Beacon Nonce `nonce`.
 * Returns the length or a negative errno. */
int mac_ft_beacon_build(const struct onrp_mac *mac, uint8_t kind, uint32_t frame,
			uint32_t nonce, uint8_t *buf, size_t cap);

/* ---- beacon_rx.c -------------------------------------------------------------- */

/* A decoded beacon PDU (cl. 5.8.2): message and the IEs we read. */
struct mac_beacon {
	uint8_t kind;          /* enum onrp_mac_beacon_kind; 0 = not a beacon of ours */
	uint32_t ft_long_id;
	struct onrp_mac_network_beacon nb;
	struct onrp_mac_cluster_beacon cb;
	bool has_rach;
	struct onrp_mac_rach rach;
	bool has_route;
	struct onrp_mac_route_info route;
	bool has_token;
	uint32_t nonce;
	bool has_cap;
	struct onrp_mac_rd_cap_short cap;
};

/* Decode a received MAC PDU: the header into *hdr (0 or a negative
 * errno); if it is a plain-text beacon of Network ID `network_id`, its
 * content into *b (b->kind != 0). */
int mac_rx_decode(const uint8_t *pdu, size_t len, uint32_t network_id, struct onrp_mac_hdr *hdr,
		  struct mac_beacon *b);

/* ---- pt.c, pt_select.c, pt_grid.c ---------------------------------------------- */

void mac_pt_start(struct onrp_mac *mac, uint64_t now);
void mac_pt_on_timer(struct onrp_mac *mac);
void mac_pt_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt);

/* Remember the FT behind a beacon heard while searching. */
void mac_pt_seen(struct onrp_mac *mac, const struct mac_beacon *b,
		 const struct onrp_phy_rx_info *rx, uint16_t carrier);
/* The FT to follow (5.1.4, A1), or -1. */
int mac_pt_choose(const struct onrp_mac *mac);

/* Take the grid from `ft` (search result): locked if it has a Cluster
 * Beacon, else acquiring from its Network Beacon. */
void mac_pt_grid_take(struct onrp_mac *mac, const struct onrp_mac_ft_seen *ft);
/* Predicted start of the frame `frames` after base. */
uint64_t mac_pt_grid_at(const struct onrp_mac *mac, uint32_t frames);
/* RX window half-width around the predicted STF. */
uint32_t mac_pt_grid_guard(const struct onrp_mac *mac, uint32_t frames);
/* A Cluster Beacon of our FT was received: re-anchor, refine the drift,
 * fill *s (LOCKED or TRACKED). */
void mac_pt_grid_update(struct onrp_mac *mac, const struct mac_beacon *b,
			const struct onrp_phy_rx_info *rx, struct onrp_mac_sync *s);

#endif /* ONRP_MAC_CORE_PRIV_H_ */
