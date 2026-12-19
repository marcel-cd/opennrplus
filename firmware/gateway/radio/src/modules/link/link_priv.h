// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * link internals shared by the files of the link module. Not an API.
 * Spec: doc/gateway/host-link.org.
 *
 *   link.c    init, the link work queue, frame dispatch, counters
 *   uart.c    async UART: DMA buffers, RX ring, link_send()
 *   slip.c    SLIP + CRC-16 framing (encode, decode)
 *   ctrl.c    control frames (`?M`/`!M`, `?V`/`!V`, `!F`, `!J`, `!K`)
 *   hb.c      `!H` the heartbeat
 *   mac_cfg.c `!C` the MAC configuration (rule C2)
 *   airtime.c `!A` the airtime profiles
 *   settings.c `!S` the settings
 *   diag.c    `?D` / `!D` diagnostics
 *   fleet.c   fleet table (`F`)
 *   update.c  the node update's `U` frames
 *   frames.c  application frames (`M`, `D`, `P`, `E`, `X`)
 */

#ifndef LINK_PRIV_H_
#define LINK_PRIV_H_

#include <stddef.h>
#include <stdint.h>

#include <zephyr/kernel.h>

#include "link.h"

#define FRAME_MAX    LINK_FRAME_MAX
#define CRC_LEN      2U
/* Worst case every byte escaped, plus two END delimiters. */
#define TX_ENC_MAX   (2U * (FRAME_MAX + CRC_LEN) + 2U)

/* Frame types (doc/gateway/host-link.org). */
#define TAG_CTRL_REPLY '!'
#define TAG_CTRL_QUERY '?'
#define TAG_FLEET      'F'
#define TAG_MESH_UP    'M'
#define TAG_DOWN       'D'
#define TAG_PLEDGE     'P'
#define TAG_DOWN_REF   'Q' /* a `D` with a reference: its fate comes as `R` */
#define TAG_RESULT     'R'
#define TAG_EVENT      'E'
#define TAG_TEST       'X'
#define TAG_UPDATE     'U'
#define TAG_PEER_UP    'N' /* a node's message to a node under another gateway */
#define TAG_PEER_DOWN  'T' /* one from under another gateway, to send down */
#define TAG_PEER_WORD  'W' /* the word on one, both ways */
#define TAG_GATEWAYS   'G' /* other gateways reached or not */

/* ---- link.c ------------------------------------------------------------------- */

/* Counters and flags; link_stats_get() hands out a copy. */
extern struct link_stats link_counters;

/* Deframing, dispatch, the heartbeat and every send run here. */
extern struct k_work_q link_wq;

/* One good frame (CRC checked, CRC stripped). Link work queue only. */
void link_dispatch(const uint8_t *f, size_t len);

/* ---- uart.c ------------------------------------------------------------------- */

bool link_uart_ready(void);
const char *link_uart_name(void);
void link_uart_work_init(void);
/* Install the UART callback and start receiving. */
int link_uart_start(void);

/* ---- slip.c ------------------------------------------------------------------- */

/* CRC + SLIP-encode `frame` into `out` (TX_ENC_MAX bytes). Returns the
 * encoded length. */
/* The frame, then `more` (a frame's payload behind its header; none: 0). */
size_t link_slip_encode(uint8_t *out, const uint8_t *frame, size_t len, const uint8_t *more,
			size_t more_len);
/* Feed one received byte to the decoder; a complete frame with a good
 * CRC goes to link_dispatch(). Link work queue only. */
void link_slip_decode_byte(uint8_t b);

/* ---- ctrl.c ------------------------------------------------------------------- */

void link_ctrl_on_query(const uint8_t *f, size_t len);
void link_ctrl_on_reply(const uint8_t *f, size_t len);

/* ---- hb.c --------------------------------------------------------------------- */

/* Its work and the tybus events it follows; then start the periodic `!H`. */
void link_hb_init(void);
void link_hb_start(void);

/* ---- mac_cfg.c ---------------------------------------------------------------- */

/* A `!C` frame (whole, tag included). Link work queue only. */
void link_mac_cfg_on_frame(const uint8_t *f, size_t len);
/* airtime.c: `!A` (after every `!V`). */
void link_airtime_announce(void);
/* diag.c: `?D`. */
void link_diag_on_query(const uint8_t *f, size_t len);

/* ---- fleet.c ------------------------------------------------------------------ */

/* `F` frame payload (after the tag). */
void link_fleet_on_frame(const uint8_t *p, size_t len);

/* ---- update.c ----------------------------------------------------------------- */

/* `U` frame payload (after the tag). */
void link_update_on_frame(const uint8_t *p, size_t len);

/* ---- frames.c ----------------------------------------------------------------- */

void link_frames_on_down(const uint8_t *f, size_t len);
void link_frames_on_pledge(const uint8_t *f, size_t len);
void link_frames_on_down_ref(const uint8_t *f, size_t len);
void link_frames_on_test(const uint8_t *frame, size_t len);

/* ---- peer.c ------------------------------------------------------------------- */

void link_peer_on_frame(const uint8_t *f, size_t len);

#endif /* LINK_PRIV_H_ */
