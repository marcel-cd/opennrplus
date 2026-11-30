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
 *   CoJP, CoJP management, CoJP relay
 *                     opaque bytes to cojp_relay
 */

#pragma once

#include "esp_err.h"

esp_err_t mesh_relay_init(void);
