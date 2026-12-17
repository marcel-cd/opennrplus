// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   net.h
 * @brief  IP transport orchestrator.
 *
 * Brings up Wi-Fi and/or Ethernet based on Kconfig and emits a single
 * NET_UP / NET_DOWN edge on the bus when *any* transport has IP.
 *
 * Backends (wifi.c / eth.c) drive the orchestrator via the internal
 * net_transport_up()/down() API in net_internal.h.
 */
#ifndef MOD_NET_H
#define MOD_NET_H

#include <stdbool.h>
#include "esp_err.h"

#include <stddef.h>

esp_err_t net_init(void);

bool net_is_up(void);

/* The gateway's name in its network: "onrp-gw-" and the last three
 * octets of its Ethernet address. Given to the DHCP server (a router
 * that keeps its devices' names answers for it) and to mDNS (.local).
 * Any time, before net_init() too. */
const char *net_hostname(void);

/* Its IPv4 address as text ("192.168.1.59"); false: none yet. */
bool net_ip_str(char *out, size_t cap);

#endif /* MOD_NET_H */
