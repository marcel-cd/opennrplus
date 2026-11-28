// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_relay.h
 * @brief Receives forwarded mesh payloads from the EFR over SLIP.
 *
 * Counterpart to efr-br/src/modules/mesh/mesh_forward.c. Registers a
 * SLIP app-frame handler for tag 'M'. Each frame's payload carries:
 *
 *   bytes  0..7  : sender EUI-64
 *   bytes  8..N  : raw payload as the leaf emitted it (mesh_frame
 *                  with a TinyFrame envelope inside, eventually
 *                  reaching a nanopb `Envelope`)
 *
 * The mesh's fd00::/64 prefix stays a private EFR-local concept —
 * nothing IPv6-routable touches the host stack. We decode just enough
 * to pick the cloud topic axis (status vs event) and forward the
 * verbatim envelope bytes inside a cloud-uplink GatewayDeviceFrame.
 */

#pragma once

#include "esp_err.h"

esp_err_t mesh_relay_init(void);
