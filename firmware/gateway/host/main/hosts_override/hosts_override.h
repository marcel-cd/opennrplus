// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hosts_override.h
 * @brief  Static hostname → IP mappings (Linux /etc/hosts equivalent).
 *
 * Backed by lwIP's DNS_LOCAL_HOSTLIST. Registers the
 * ONRP_HOSTS_OVERRIDE_{HOST,IP} pair (if set) at boot, so any
 * subsequent `gethostbyname()` / TLS hostname check routes through
 * the static entry.
 *
 * Typical use: dev Mosquitto's TLS cert lists `DNS:mosquitto`, but
 * the broker is reachable at 192.168.x.y. Connecting to
 * `mqtts://mosquitto:8883` then does TLS hostname validation against
 * the SAN (✓) while the static entry resolves to the LAN IP.
 */
#ifndef HOSTS_OVERRIDE_H
#define HOSTS_OVERRIDE_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t hosts_override_init(void);

#ifdef __cplusplus
}
#endif

#endif /* HOSTS_OVERRIDE_H */
