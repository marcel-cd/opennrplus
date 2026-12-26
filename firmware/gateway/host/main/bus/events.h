// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
 * cloud added the gateway, or gave it a new certificate or its broker's
 * new address; all of it is stored — mqtt.c builds its client with it,
 * the modules subscribe below the topic root. FORGOTTEN: the certificate
 * and the code were wiped (the cloud no longer lists the gateway, or a
 * person let it go) — mqtt.c drops its client, and every module that
 * holds something of that cloud's network clears it (net_config,
 * device_roster, the join server); the gateway says hello again. No
 * payload. */
TB_EVENT_GLOBAL(CLOUD, ENROLLED);
TB_EVENT_GLOBAL(CLOUD, FORGOTTEN);

/* BUTTON_* — emitted by the join server (join_button.c). HELD: the
 * gateway's button was held for 3 seconds: the setup page opens. SHORT:
 * it was let go before: the page counts it if an action waits there. No
 * payload. */
TB_EVENT_GLOBAL(BUTTON, HELD);
TB_EVENT_GLOBAL(BUTTON, SHORT);

/* TIME_* — emitted by time_sync.c after the first SNTP sync since
 * boot. Wall-clock-dependent code (TLS cert validation, ISO-8601
 * timestamps, OTA validity checks) waits for this. */
TB_EVENT_GLOBAL(TIME, SYNCED);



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
 * NetworkConfig changed (the network's join key, the Long RD ID block).
 * The join server takes the new key. No payload. */
TB_EVENT_GLOBAL(NETCFG, JOIN);

/* NETCFG_KEYS — emitted by net_config when the MAC keys of the cloud's
 * NetworkConfig changed (their Key Index, a second pair: a rekey).
 * The join server hands the newest pair to its nodes. No payload. */
TB_EVENT_GLOBAL(NETCFG, KEYS);

/* NETCFG_MAC — emitted by net_config when the MAC configuration of the
 * cloud's NetworkConfig changed: the join server hands it
 * to every node. No payload. */
TB_EVENT_GLOBAL(NETCFG, MAC);

/* NETCFG_LEFT — emitted by net_config when the network this gateway
 * followed (another gateway's, doc/architecture.org J3) went with its
 * cloud: the join server drops the nodes and their records. A gateway
 * that runs its own network keeps them. No payload. */
TB_EVENT_GLOBAL(NETCFG, LEFT);

/* ROSTER_CHANGED — emitted by device_roster after it took a roster from
 * the cloud (the joined nodes, the ones the cloud decided on).
 * The join server drops the nodes the cloud released or blocked.
 * No payload. */
TB_EVENT_GLOBAL(ROSTER, CHANGED);

/* JOIN_WINDOW — emitted by the join server when joining opens or closes
 * at this gateway (the Local or the Remote window): gw_status
 * sends the status at once. No payload. */
TB_EVENT_GLOBAL(JOIN, WINDOW);

/* Payload shapes for events that carry data. */
typedef struct {
	int node_count;
	int mesh_depth;
} mesh_snapshot_t;

#endif /* BUS_EVENTS_H */
