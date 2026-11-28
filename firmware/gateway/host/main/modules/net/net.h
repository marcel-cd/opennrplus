// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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

esp_err_t net_init(void);

bool net_is_up(void);

#endif /* MOD_NET_H */
