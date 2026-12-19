// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * link — the radio side of the host ↔ radio UART link.
 *
 * Spec: doc/gateway/host-link.org (SLIP framing plus CRC-16, versions,
 * heartbeat, the OpenNR+ `!F` layout, Long RD IDs in `F`).
 * uart1 at 1 Mbaud with RTS/CTS (see the board overlay), async API (DMA).
 *
 * Threads: the UART callback (ISR) only moves bytes into a ring buffer;
 * deframing, dispatch, the heartbeat and every send run on the link's
 * own work queue. link_send() may also be called from any thread (shell,
 * the MAC side's tybus handlers), never from an ISR.
 */

#ifndef LINK_H_
#define LINK_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINK_VERSION       15U /* 15: `N` / `T` a message between nodes under different gateways, `W` the word on it, `G` other gateways reached (rule D2); 14: `M` with hops and delay, `Q` a `D` with a reference and `R` its result; 13: `M` / `D` on the app's own endpoint 0x1C74 / 0x1C75 (doc/cloud/app-messages.org); 12: `U` the node update's file and control; 11: `!C` the whole MAC configuration — the radio has none of its own (C2); 10: frames of up to 1536 octets, a message of 1500; 9: QoS 1 — `M` / `D` on the endpoint 0x1C72; 8: `!C` / `!S` numbered settings (onrp.cfg.MacConfig), `!A` the profile id; 7: `!S` the settings; 6: `?D` / `!D` diagnostics (doc/stack/diagnostics.org); 5: `!A` the airtime profiles; 4: `!K` the MAC key pairs by Key Index (K2); 3: `!J` joining open / closed (J2); 2: `M` / `D` / `P` carry the CVG endpoint */
/* The link's own parameters, the same on both sides (the host's
 * slip_bridge.h) and no network's choice: not in the settings file. */
#define LINK_HEARTBEAT_MS  2000U /* `!H` period; the host resets the radio after 3 missed */
/* The largest frame, before SLIP and without its CRC: a message of 1500
 * octets with the 11 before it in an `M` / `D` frame. A longer one is
 * dropped on receive and refused on send. */
#define LINK_FRAME_MAX     1536U
#define LINK_EUI64_LEN     8U
#define LINK_KEY_LEN       16U

/* Network configuration pushed by the host (`!F`). */
struct link_net_cfg {
	uint32_t network_id;      /* -4 4.2.3.1 */
	uint32_t sink_long_rd_id; /* our own Long RD ID, -4 4.2.3.2 */
	uint8_t key_cipher[LINK_KEY_LEN];    /* MAC security mode 1, -4 5.9 */
	uint8_t key_integrity[LINK_KEY_LEN];
	uint16_t channel;         /* 0 = scan (-4 5.1) */
};

/* The last `!C` (rule C2): the network's MAC
 * configuration as the host worked it out, an encoded onrp.cfg.MacConfig
 * with every field, into out (at most ONRP_MAC_CFG_PB_MAX octets,
 * <onrp/mac/config_pb.h>). Returns its length — 0: an empty one, the
 * host has none — or -1 if none came yet (or it does not fit cap).
 * out NULL: its length only. */
int link_mac_cfg_get(uint8_t *out, size_t cap);

struct link_stats {
	uint32_t rx_frames;   /* good frames (CRC ok) */
	uint32_t tx_frames;
	uint32_t rx_bytes;    /* raw UART bytes */
	uint32_t tx_bytes;
	uint32_t crc_errors;
	uint32_t rx_overflows;   /* ring buffer or frame too long */
	uint32_t uart_errors;    /* UART_RX_STOPPED (framing, overrun, …) */
	uint32_t tx_errors;      /* timeouts / refused sends */
	uint32_t unknown;        /* frames nobody handles */
	uint32_t dropped_d;      /* `D` downlinks dropped: too short, no MAC */
	uint32_t dropped_p;      /* `P` downlinks dropped: too short, no MAC */
	uint32_t echo_rx;        /* `X` echo replies received */
	bool cfg_received;
};

/* Start the UART, the work queue and the heartbeat; announce `?F` and
 * the fleet SYNC_REQUEST to the host. */
int link_init(void);

/* Diagnostics (diag.c): the host's `?D` calls cb on the link
 * work queue with the round's number; each section goes back as one
 * `!D` (an encoded onrp.diag.Report, at most a frame): 0 or an error. */
typedef void (*link_diag_cb_t)(uint32_t seq);
void link_diag_set(link_diag_cb_t cb);
int link_diag_send(uint32_t seq, const uint8_t *report, size_t len);
/* The modem firmware's version (AT+CGMR); 0 and "" if the modem does not
 * answer. */
size_t link_modem_fw_version(char *buf, size_t cap);

/* Send `!V` (link, firmware and modem firmware versions), then `!A` (the
 * airtime profiles, airtime.c) and `!S` (the settings). Called once at
 * the end of boot, when the modem version is readable, and on every `?V`. */
void link_announce_version(void);

/* The settings (settings.c): cb sends them as `!S` parts —
 * an encoded onrp.settings.Settings each, at most LINK_SETTINGS_PART_MAX
 * octets, index of total — after every `!V`; link_settings_announce()
 * runs it at other times (a configuration applied). */
#define LINK_SETTINGS_PART_MAX (LINK_FRAME_MAX - 4U)
typedef void (*link_settings_cb_t)(void);
void link_settings_set(link_settings_cb_t cb);
void link_settings_announce(void);
int link_settings_send(uint8_t index, uint8_t total, const uint8_t *part, size_t len);

/* Send one frame (unframed; the link adds CRC + SLIP). Blocks until it
 * is on the wire or times out. Not from ISRs. */
int link_send(const uint8_t *frame, size_t len);
/* The same for a frame in two parts — its header, then `more` (a long
 * payload where it lies): no copy of the two into one. */
int link_send2(const uint8_t *frame, size_t len, const uint8_t *more, size_t more_len);

/* The last `!F`; false if none arrived or it can't run a MAC (zero ID
 * or all-zero keys — the spec's "keep the MAC down"). */
bool link_net_cfg_get(struct link_net_cfg *out);
bool link_net_cfg_received(void);

void link_stats_get(struct link_stats *out);

/* Fleet table (filled by the host's `F` frames). */
size_t link_fleet_count(void);
bool link_fleet_eui_for(uint32_t long_rd_id, uint8_t eui64[LINK_EUI64_LEN]);
/* Visit every entry; return false from the visitor to stop. */
void link_fleet_foreach(bool (*visit)(const uint8_t eui64[LINK_EUI64_LEN],
				      uint8_t hw_model, uint32_t long_rd_id,
				      void *user),
			void *user);

/* Identity (doc/gateway/host-link.org): a node's EUI-64 from the fleet
 * table, else its pseudo EUI-64 (onrp/id.h); and back — a pseudo EUI-64
 * stands for its Long RD ID, any other is looked up in the fleet table
 * (false: unknown). */
void link_eui_of(uint32_t long_rd_id, uint8_t eui64[LINK_EUI64_LEN]);
bool link_long_id_of(const uint8_t eui64[LINK_EUI64_LEN], uint32_t *long_rd_id);

/* Uplink to the host (`M`: EUI-64, CVG endpoint, the hops it took and its
 * delay in ms — LINK_DELAY_UNKNOWN: not known —, payload) and child
 * events (`E`), for the MAC side. */
#define LINK_DELAY_UNKNOWN 0xFFFFFFFFU
int link_uplink(const uint8_t eui64[LINK_EUI64_LEN], uint16_t ep, uint8_t hops,
		uint32_t delay_ms, const uint8_t *payload, size_t len);
/* A `D` frame from the host, a `Q` frame (a `D` with a reference, ref not
 * 0: its fate is owed with link_down_result()), or a `P` frame (pledge:
 * for a join link without MAC security) (link work queue; payload
 * valid during the call only). Without a handler they are dropped and
 * counted. */
typedef void (*link_down_cb_t)(const uint8_t eui64[LINK_EUI64_LEN], uint16_t ep,
			       const uint8_t *payload, size_t len, uint16_t ref, bool pledge);
/* `R` to the host: what became of the `Q` with that reference. */
int link_down_result(uint16_t ref, bool delivered);
void link_down_handler_set(link_down_cb_t cb);
/* Between nodes under different gateways (rule D2, link version 15):
 * `N` to the host, a node's message to a node under another gateway;
 * from the host `T` one from under another gateway for the sink to send
 * down, `W` the word for a sender here, `G` other gateways reached (the
 * host has a cloud) or not; `W` to the host, the word on a `T`. The
 * handlers run on the link work queue, the message valid during the call
 * only. age_ms LINK_DELAY_UNKNOWN: not known. */
struct link_peer_msg {
	uint32_t from, to;
	uint16_t ep, num;
	uint8_t qos, hops;
	uint32_t age_ms, life_ms;
	const uint8_t *data;
	size_t len;
};
struct link_peer_cb {
	void (*down)(const struct link_peer_msg *m);
	void (*word)(uint32_t to, uint16_t num, bool delivered);
	void (*gateways)(bool on);
};
int link_peer_up(const struct link_peer_msg *m);
int link_peer_word(uint32_t to, uint16_t num, bool delivered, uint32_t life_ms);
void link_peer_handlers_set(const struct link_peer_cb *cb);
/* `!J` from the host: joining open for `seconds`, 0 closed,
 * LINK_JOIN_UNTIL_CLOSED until closed (link work queue).
 * Without a handler it is counted as unknown. */
#define LINK_JOIN_UNTIL_CLOSED 0xFFFFFFFFU
typedef void (*link_join_cb_t)(uint32_t seconds);
void link_join_handler_set(link_join_cb_t cb);

/* `!K` (K2): the pair the FT seals with and a second one it
 * only opens with, each under its Key Index (TS 103 636-4 6.4.3.1);
 * other_index LINK_KEY_NONE: none. Once one came, the FT takes its keys
 * from it, not from `!F`. Called on the link work queue. */
#define LINK_KEY_NONE 0xFFU

struct link_keys {
	uint8_t seal_index;
	uint8_t seal_cipher[LINK_KEY_LEN];
	uint8_t seal_integrity[LINK_KEY_LEN];
	uint8_t other_index;
	uint8_t other_cipher[LINK_KEY_LEN];
	uint8_t other_integrity[LINK_KEY_LEN];
};

typedef void (*link_keys_cb_t)(const struct link_keys *k);
void link_keys_handler_set(link_keys_cb_t cb);
enum link_child_event {
	LINK_CHILD_JOINED = 0x01,
	LINK_CHILD_LOST = 0x02,
};
int link_child_event(enum link_child_event ev,
		     const uint8_t eui64[LINK_EUI64_LEN], uint32_t long_rd_id);
/* The children the MAC has, for the heartbeat (`!H` children). Any
 * thread. */
void link_children_set(uint16_t n);

/* The node update (`U` frames): a block of the update file the
 * host keeps (status 0 ok, 1 no such file, 2 beyond its end; data valid
 * during the call only) and the OTA Control Element for the CDD with its
 * number (n 0: none). Both on the link work queue. */
typedef void (*link_update_block_cb_t)(uint16_t image_id, uint32_t off, uint8_t status,
				       const uint8_t *data, size_t len);
typedef void (*link_update_control_cb_t)(uint8_t seq, const uint8_t *elem, size_t n);
void link_update_handlers_set(link_update_block_cb_t block, link_update_control_cb_t control);
/* Ask the host for `len` octets of file `image_id` from `off` (`U` 0x01). */
int link_update_read(uint16_t image_id, uint32_t off, uint16_t len);

/* Bench test: send `n` echo requests of `len` bytes (`X` frames, the host
 * answers each) and wait up to 1 s for the replies. */
int link_echo_test(uint32_t n, uint16_t len, uint32_t *replies,
		   uint32_t *elapsed_ms);

#endif /* LINK_H_ */
