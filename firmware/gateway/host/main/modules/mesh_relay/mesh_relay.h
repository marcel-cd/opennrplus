// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_relay.h
 * @brief Uplink data from the radio (`M` frames) to the cloud.
 *
 * Registers a SLIP app-frame handler for tag 'M' (doc/gateway/host-link.md):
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
 *                     not served (plan 5.5, 4.5): logged and dropped
 */

#pragma once

#include "esp_err.h"

esp_err_t mesh_relay_init(void);

/* The cloud's commands to a node, tb/<gw>/dev/+/cmd, as `D` frames
 * (mesh_down.c, plan 01 5.3). mesh_relay_init() calls it. */
void mesh_down_init(void);
