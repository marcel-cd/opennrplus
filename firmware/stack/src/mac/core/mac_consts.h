// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC's own constants (doc/stack/settings.org): values the
 * standard fixes and the implementation's choices — not settings. What a
 * network may set is in the settings file (firmware/conf/), through
 * Kconfig.conf; nothing here is meant to be changed per network. Each
 * with where it comes from. Formulas built on them stay where they are
 * used.
 */

#ifndef ONRP_MAC_CONSTS_H_
#define ONRP_MAC_CONSTS_H_

#include <onrp/phy/types.h>

/* ---- From TS 103 636-4 (band 1) ------------------------------------------------ */

/* dectRachResourceFailure (7.3): a PT gives up random access after this. */
#define MAC_RACH_FAIL_MS 10000U
/* dectProTime for scheduled resources (7.3): the last-minute scan is
 * repeated at least this often (frames). */
#define MAC_LMS_MAX_FRAMES 80U
/* scanStatusValid (7.2): a channel scan holds this long. */
#define MAC_SCAN_STATUS_VALID_MS 300000U
/* RSSI_THRESHOLD_MIN (7.2): a subslot at or below is free. */
#define MAC_RSSI_THRESHOLD_MIN_DBM (-85)

/* ---- Implementation choices (impl.) ---------------------------------------------- */

/* The MCS of everything a node needs before it has a link, and of what
 * every node in a cell must hear: beacons, association, "route for me"
 *. QPSK 1/2: the network reaches as far as this carries; a
 * link's data adapts between it and radio.mcs (la.c). A network built with
 * a lower radio.mcs uses that (mac_sig_mcs()). */
#define MAC_SIG_MCS 1U

/* Beacon area: the first 2 slots (4 subslots), only in frames with a
 * beacon; a Cluster Beacon of 39 octets takes 3 at MCS1. */
#define MAC_BEACON_AREA 4U
/* Response window of the RACH IE: value + 1 subslots for a HARQ answer
 * at n + D + 1; an Association Request (format 001) waits one frame
 * anyway (6.4.3.4) and is answered in the frame's response block. */
#define MAC_RACH_RESP_WINDOW 3U
/* RX windows open this early / stay this much longer for clock error,
 * and the least guard of a window on the allocation (T2). */
#define MAC_RX_GUARD_US 50U
/* FT and PT clock errors together: 2 × 25 ppm. */
#define MAC_CLOCK_PPM_MAX 50U
/* FT: frames a last-minute scan may move to find one without own work. */
#define MAC_LMS_SEARCH 20U
/* FT: a channel measurement the radio refused or ran late is tried this
 * often. */
#define MAC_SCAN_RETRIES 3U
/* FT of a router: a first scan that finds no whole frame free of its PT's
 * times (ft_quiet.c) is tried again after this, with the times as they
 * are then. A slot moves seldom; its parent's ask lapses after three
 * keep-alive periods at the earliest (30 s). */
#define MAC_SCAN_AGAIN_MS 10000U
/* ... and this often in all; then the role goes back (pt_route.c). Three,
 * at once and 10 and 20 s later: its parent's ask stands three keep-alive
 * periods at the least (30 s, ft_route.c) and reaches the node with an
 * answer, up to one of those periods after it began, so 20 s of it are
 * sure to be left. A cell begun later could be one its parent no longer
 * counts on. Enough for what passes (its PT between two parents); a slot
 * that takes every frame does not pass. */
#define MAC_SCAN_TRIES 3U
/* FT: feedback of a child that listens comes within this many door
 * periods, else its DL TB goes again. */
#define MAC_ACK_DOORS 3U
/* PT: a search listens one cluster period and this many frames more. */
#define MAC_SEARCH_EXTRA_FRAMES 2U
/* PT: a refused RX is tried again after this many frames (1 s). */
#define MAC_RX_RETRY_FRAMES 100U
/* PT: Association Requests unanswered in a row before it gives up
 * (pt_noresp.c; 5.3.3 bounds no such series while RACH IEs come). With
 * CW doubling from CW_MIN to CW_MAX that is 10-15 s at the defaults; a
 * busy door alone makes 16 misses in a row unlikely (50 % each: 1.5e-5). */
#define MAC_ASSOC_NORESP_MAX 16U
/* PT: refusals of a mode change in a row for a Beacon Nonce its parent did
 * not send, before it pauses (pt_route.c). */
#define MAC_MODE_ERRS_MAX 4U
/* PT: an FT it hears but cannot ask for this long and two of its Cluster
 * Beacon periods (no door in its beacons, or one its own cell always has
 * the time of): FT selection again. */
#define MAC_ASSOC_MUTE_MS 30000U
/* PT: an FT that gave no valid answer ranks behind the others this long
 * (pt_trust.c): several rounds of a search among FTs that do not answer,
 * short enough for one that is back. */
#define MAC_DOUBT_S 600U
/* PT of a router: a move asks this often, and this long at most
 * (pt_try.c); its parent forgets it only after keepalive.forget_after
 * keep-alives (30 s at the defaults). */
#define MAC_MOVE_REQUESTS 5U
#define MAC_MOVE_TRY_MS   3000U
/* ... how long the old parent's release may wait for its slot, and the
 * longest pause after moves that failed. */
#define MAC_MOVE_RELEASE_MS 1000U
#define MAC_MOVE_PAUSE_MAX_S 86400U
/* PT: a broadcast window in which nothing came for this long
 * is dropped by the PT itself: a lost end must not keep a low-power node
 * listening every frame. */
#define MAC_WIN_IDLE_S 60U
/* FT: telling children of the window takes DL queue entries of their
 * own; this many stay free for data. */
#define MAC_WIN_DLQ_SPARE 2U

#endif /* ONRP_MAC_CONSTS_H_ */
