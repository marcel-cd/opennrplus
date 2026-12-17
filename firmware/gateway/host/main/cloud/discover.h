// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   discover.h
 * @brief  mDNS: the gateway's own name in its LAN, and the cloud that
 *         announces itself there (DNS-SD service _opennrplus._tcp;
 *         rule G1, "Same LAN").
 */
#ifndef CLOUD_DISCOVER_H
#define CLOUD_DISCOVER_H

#include <stddef.h>

#include "esp_err.h"

/**
 * Start mDNS and name the gateway onrp-gw-<the last three octets of its
 * Ethernet MAC address, hex>: its setup page is then at
 * http://onrp-gw-xxxxxx.local/. After esp_netif and the default event
 * loop, before the transports start.
 */
esp_err_t discover_init(void);

/* "onrp-gw-xxxxxx" (without ".local"); "" before discover_init(). */
const char *discover_hostname(void);

/**
 * Ask the LAN for a cloud and wait a few seconds for the answers. The
 * first one's IPv4 address, port and TXT entry `path` make the base URL
 * "http://<ip>:<port><path>" (cloud_url.h; at least CLOUD_URL_MAX).
 *
 * A cloud's host with several interfaces announces all their addresses:
 * those in the gateway's own network are taken first, and `turn` (0, 1,
 * …) picks the next of them — count it up when nobody answered at the
 * address of the turn before.
 *
 * @return ESP_OK; ESP_ERR_NOT_FOUND: no cloud answered; else mDNS's
 *         error.
 */
esp_err_t discover_cloud(char *url, size_t cap, unsigned int turn);

#endif /* CLOUD_DISCOVER_H */
