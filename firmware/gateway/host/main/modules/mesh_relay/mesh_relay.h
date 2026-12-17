// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_relay.h
 * @brief Uplink data from the radio (`M` frames) to the cloud.
 *
 * Registers a SLIP app-frame handler for tag 'M' (doc/gateway/host-link.org):
 * the node's EUI-64, the CVG endpoint (onrp/cvg/ep.h), the payload. By
 * endpoint:
 *
 *   application       a nanopb onrp.mesh.Envelope: decoded just enough to
 *                     pick the topic axis (status / event), forwarded
 *                     verbatim in a cloud-uplink GatewayDeviceFrame on
 *                     tb/<gw>/dev/<eui64>/<axis>; anything that is not an
 *                     Envelope is logged and dropped
 *   CoJP              a pledge's join: to the join server (join_server.h)
 *   CoJP management, CoJP relay
 *                     not served: logged and dropped
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "sdkconfig.h"

/* The largest message of a node, up or down: the network's (the settings
 * file). */
#define MESH_MSG_MAX ((size_t)CONFIG_ONRP_NET_SDU_MAX)

esp_err_t mesh_relay_init(void);

/* mesh_update.c: a node's update report (endpoint 0x1C73) to
 * tb/<gw>/dev/<eui64>/update. */
void mesh_update_report(const char *eui_hex, const uint8_t *p, size_t len);

/* M frames relayed to the cloud and those that failed (decode, publish)
 * since boot (the diagnostics). */
void mesh_relay_counts(uint32_t *up, uint32_t *errors);

/* The cloud's commands to a node, tb/<gw>/dev/+/cmd, as `D` frames
 * (mesh_down.c). mesh_relay_init() calls it. */
void mesh_down_init(void);

/* What became of a message to a node (mesh_result.c, link version 14).
 * mesh_result_expect(): the number the `Q` frame for the cloud's message
 * cloud_ref goes out under; the radio's `R` with it tells the cloud. 0:
 * not set up. mesh_result_now(): told at once (the radio never got it). */
void mesh_result_init(void);
uint16_t mesh_result_expect(const uint8_t eui64[8], uint32_t cloud_ref);
void mesh_result_now(const uint8_t eui64[8], uint32_t cloud_ref, bool delivered);
