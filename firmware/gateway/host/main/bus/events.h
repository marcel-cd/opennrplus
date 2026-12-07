// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   events.h
 * @brief  Global event identifiers for cross-module communication.
 *
 * Module-private events live in the module's own header. Anything on
 * this list can be subscribed to by any module.
 */
#ifndef BUS_EVENTS_H
#define BUS_EVENTS_H

#include <stdint.h>
#include "tybus.h"

/* NET_* — lifecycle of the IP transport (Wi-Fi today, Ethernet soon). */
TB_EVENT_GLOBAL(NET, UP);    /* IP acquired */
TB_EVENT_GLOBAL(NET, DOWN);  /* link lost or not yet up */

/* BROKER_* — broker session lifecycle. Tag renamed from MQTT to avoid
 * colliding with esp-mqtt's `MQTT_EVENT_CONNECTED` enum constant.
 * DISCONNECTED: a session ended. CONNECT_FAILED: an attempt to connect
 * failed while there was no session (no route, a refused handshake) —
 * once per attempt. No payload. */
TB_EVENT_GLOBAL(BROKER, CONNECTED);
TB_EVENT_GLOBAL(BROKER, DISCONNECTED);
TB_EVENT_GLOBAL(BROKER, CONNECT_FAILED);

/* GW_* — periodic tick from gw_status, mesh snapshot updates. */
TB_EVENT_GLOBAL(GW, TICK);
TB_EVENT_GLOBAL(GW, MESH_UPDATE);   /* data = mesh_snapshot_t* */

/* CONFIG_* — emitted by the config registry after a batch of writes is
 * committed. Subscribers (wifi.c, mqtt.c, …) re-read the keys they care
 * about and restart their backends if relevant. */
TB_EVENT_GLOBAL(CONFIG, COMMITTED);

/* BLE_* — emitted by the BLE module when a peer connects/disconnects.
 * Other modules (commission_window, status_stream) subscribe. */
TB_EVENT_GLOBAL(BLE, LINK_UP);     /* data = NULL (conn handle in ble_active_conn_handle()) */
TB_EVENT_GLOBAL(BLE, LINK_DOWN);

/* COMMISSION_* — emitted by the commission_window module when its
 * window state flips. Mutating BLE handlers consult
 * commission_window_is_open() before accepting writes. */
TB_EVENT_GLOBAL(COMMISSION, WINDOW_OPEN);
TB_EVENT_GLOBAL(COMMISSION, WINDOW_CLOSED);

/* CLOUD_* — the gateway and its cloud (cloud/hello.c). ENROLLED: a
 * cloud added the gateway, or gave it a new certificate; its code and
 * certificate are stored — mqtt.c builds its client with them, the
 * modules subscribe below the topic root. FORGOTTEN: the certificate
 * and the code were wiped (the cloud no longer lists the gateway, or a
 * person let it go) — mqtt.c drops its client, and every module that
 * holds something of that cloud's network clears it (net_config,
 * device_roster, the join server); the gateway says hello again. No
 * payload. */
TB_EVENT_GLOBAL(CLOUD, ENROLLED);
TB_EVENT_GLOBAL(CLOUD, FORGOTTEN);

/* BUTTON_HELD — emitted by the join server when the gateway's button
 * was held for 3 seconds (join_button.c): the setup page opens. No
 * payload. */
TB_EVENT_GLOBAL(BUTTON, HELD);

/* TIME_* — emitted by time_sync.c after the first SNTP sync since
 * boot. Wall-clock-dependent code (TLS cert validation, ISO-8601
 * timestamps, OTA validity checks) waits for this. */
TB_EVENT_GLOBAL(TIME, SYNCED);

/* OTA_* — emitted by the flasher (host/main/ota/flasher.c) at each
 * progress milestone. Subscribers: BLE FirmwareUpdateProgress notifier
 * (handlers/firmware.c) — the cloud already gets MQTT-emitted progress
 * separately. Payload: ota_progress_t. */
TB_EVENT_GLOBAL(OTA, PROGRESS);

/* MESH_OTA_LEAF_RESULT — emitted by mesh_relay when the inner
 * onrp.mesh.Envelope carries a OnrpOtaResult variant. Same frame
 * is also auto-forwarded to the cloud on tb/<gw>/dev/<eui64hex>/event
 * via the normal forward path; this event additionally drives the
 * mesh-OTA orchestrator's SELECTED-slot target tracking (free the
 * slot when all targets have reported). Payload:
 * mesh_ota_leaf_result_evt_t. */
TB_EVENT_GLOBAL(MESH_OTA, LEAF_RESULT);


/* SLIP_* — emitted by slip_bridge.c the first time the radio answers
 * (any `!` reply or `?F`). Indicates the radio is up and the UART is
 * talking. net_config / slip_fleet use it as the "push the network
 * config and the fleet table now" trigger, so the radio gets them on
 * every gateway boot without its own persistence. */
TB_EVENT_GLOBAL(SLIP, LINK_ALIVE);

/* Emitted on every `?F` from the radio — it has just (re)booted and
 * wants the current network config. Catches a radio reset while the
 * host stayed up (LINK_ALIVE is one-shot). */
TB_EVENT_GLOBAL(SLIP, FLEET_REQUESTED);

/* Emitted by slip_supervise.c after the supervision pulsed the radio's
 * reset (missed heartbeats or a link-version mismatch). gw_status
 * publishes a status right away (radio_firmware empty until the radio
 * announces itself again). No payload. */
TB_EVENT_GLOBAL(SLIP, RADIO_RESET);

/* NETCFG_JOIN — emitted by net_config when the join part of the cloud's
 * NetworkConfig changed (the network's join key, the Long RD ID block;
 * plan 3.4c). The join server takes the new key. No payload. */
TB_EVENT_GLOBAL(NETCFG, JOIN);

/* NETCFG_KEYS — emitted by net_config when the MAC keys of the cloud's
 * NetworkConfig changed (their Key Index, a second pair: a rekey, plan
 * 5.5). The join server hands the newest pair to its nodes. No payload. */
TB_EVENT_GLOBAL(NETCFG, KEYS);

/* NETCFG_MAC — emitted by net_config when the MAC configuration of the
 * cloud's NetworkConfig changed (plan 4.5d-3c): the join server hands it
 * to every node. No payload. */
TB_EVENT_GLOBAL(NETCFG, MAC);

/* ROSTER_CHANGED — emitted by device_roster after it took a roster from
 * the cloud (the joined nodes, the ones the cloud decided on; plan
 * 3.4d1). The join server drops the nodes the cloud released or blocked.
 * No payload. */
TB_EVENT_GLOBAL(ROSTER, CHANGED);

/* JOIN_WINDOW — emitted by the join server when joining opens or closes
 * at this gateway (the Local or the Remote window, plan 3.4d2): gw_status
 * sends the status at once. No payload. */
TB_EVENT_GLOBAL(JOIN, WINDOW);

/* Payload shapes for events that carry data. */
typedef struct {
	int node_count;
	int mesh_depth;
} mesh_snapshot_t;

/* OTA_EVENT_PROGRESS payload. Phase values mirror the proto's
 * FirmwareUpdateProgress.Phase enum so handlers can pass through
 * without translation. */
typedef enum {
	OTA_PHASE_IDLE      = 0,
	OTA_PHASE_FETCHING  = 1,
	OTA_PHASE_WRITING   = 2,
	OTA_PHASE_VERIFYING = 3,
	OTA_PHASE_APPLYING  = 4,
	OTA_PHASE_DONE      = 5,
	OTA_PHASE_ERROR     = 6,
} ota_phase_t;

typedef struct {
	ota_phase_t phase;
	uint32_t    bytes_written;
	uint32_t    total_bytes;
	char        error_message[64];   /* "" when phase != ERROR */
} ota_progress_t;

/* MESH_OTA_EVENT_LEAF_RESULT payload. `status` is the proto enum
 * onrp_mesh_OnrpOtaResult_Status (0 = OK, 1.. = various failures);
 * we keep it as uint8_t here to avoid pulling the proto header into
 * everyone's events.h.
 *
 * The leaf's OnrpOtaResult.error_message is NOT carried in this
 * event — it already reaches the cloud verbatim on the per-device
 * event topic (tb/<gw>/dev/<eui64hex>/event) via mesh_relay's
 * forward_device_frame path. The rollout-status surface only needs
 * the (eui64, status) tuple. */
typedef struct {
	uint8_t eui64[8];
	uint8_t status;
} mesh_ota_leaf_result_evt_t;

#endif /* BUS_EVENTS_H */
