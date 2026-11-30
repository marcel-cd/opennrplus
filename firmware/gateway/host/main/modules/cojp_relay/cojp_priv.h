// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_relay internals shared by its files. Not an API.
 *
 *   cojp_relay.c     uplinks to MQTT, the subscription, init
 *   cojp_downlink.c  `cojp_cmd` from MQTT to the radio (`P` / `D` frames)
 *   cojp_pending.c   which way each pledge came in
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 16 hex chars + NUL, MSB first (the topic axis). */
void cojp_eui64_to_hex(const uint8_t eui[8], char out[17]);

/* ---- cojp_pending.c ------------------------------------------------------- */

struct cojp_pending {
    uint8_t  pledge_eui64[8];
    uint8_t  jp_n_eui64[8];
    bool     is_direct;
    bool     used;
    int64_t  last_seen_us;
};

/* Remember (or refresh) how a pledge's uplink came in: direct, or through
 * the Join Proxy jp_n (NULL for direct). */
void cojp_pending_remember(const uint8_t pledge_eui64[8],
                           const uint8_t jp_n_eui64_or_null[8],
                           bool is_direct);

/* The pledge's entry, or NULL if unknown / expired. Valid until the next
 * cojp_pending_remember(). */
const struct cojp_pending *cojp_pending_lookup(const uint8_t pledge_eui64[8]);

/* ---- cojp_downlink.c ------------------------------------------------------ */

/* The MQTT handler of tb/<gw>/dev/+/cojp_cmd. */
void cojp_downlink_on_mqtt(const char *topic, size_t topic_len,
                           const void *data, size_t data_len, void *user);
