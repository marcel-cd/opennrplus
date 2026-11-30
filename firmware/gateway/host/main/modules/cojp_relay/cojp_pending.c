// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * cojp_pending.c — the per-pledge pending-table of cojp_relay: which way
 * a pledge's Join Request came in, so the Join Response goes back the
 * same way (cojp_priv.h).
 *
 * Entries are inserted on every uplink (which refreshes last_seen) and
 * consumed on the matching downlink. Lazily GC'd: lookups skip expired
 * entries; inserts reclaim the oldest slot. No locks — the uplinks come
 * from the slip_rx task, the lookups from the esp-mqtt task; the lookups
 * are short and tolerate a torn read (worst case: one downlink dropped,
 * the pledge retries).
 */

#include <string.h>

#include "esp_timer.h"

#include "cojp_priv.h"

#define COJP_PENDING_MAX      16
#define COJP_PENDING_TTL_US   (300ULL * 1000ULL * 1000ULL)  /* 5 min */

static struct cojp_pending s_pending[COJP_PENDING_MAX];

static void
fill(struct cojp_pending *p, const uint8_t pledge_eui64[8],
     const uint8_t jp_n_eui64_or_null[8], bool is_direct, int64_t now)
{
    memcpy(p->pledge_eui64, pledge_eui64, 8);
    if (jp_n_eui64_or_null) {
        memcpy(p->jp_n_eui64, jp_n_eui64_or_null, 8);
    } else {
        memset(p->jp_n_eui64, 0, 8);
    }
    p->is_direct    = is_direct;
    p->used         = true;
    p->last_seen_us = now;
}

void
cojp_pending_remember(const uint8_t pledge_eui64[8],
                      const uint8_t jp_n_eui64_or_null[8],
                      bool is_direct)
{
    int64_t now = esp_timer_get_time();
    int oldest = 0;
    int64_t oldest_seen = INT64_MAX;

    for (int i = 0; i < COJP_PENDING_MAX; i++) {
        if (s_pending[i].used &&
            memcmp(s_pending[i].pledge_eui64, pledge_eui64, 8) == 0) {
            /* Refresh in place; the route may have changed (the pledge
             * moved to another Join Proxy). */
            fill(&s_pending[i], pledge_eui64, jp_n_eui64_or_null, is_direct, now);
            return;
        }
        if (!s_pending[i].used ||
            (now - s_pending[i].last_seen_us > (int64_t)COJP_PENDING_TTL_US)) {
            oldest = i;
            oldest_seen = 0;  /* prefer empty/expired slots */
            break;
        }
        if (s_pending[i].last_seen_us < oldest_seen) {
            oldest_seen = s_pending[i].last_seen_us;
            oldest = i;
        }
    }
    fill(&s_pending[oldest], pledge_eui64, jp_n_eui64_or_null, is_direct, now);
}

const struct cojp_pending *
cojp_pending_lookup(const uint8_t pledge_eui64[8])
{
    int64_t now = esp_timer_get_time();

    for (int i = 0; i < COJP_PENDING_MAX; i++) {
        if (!s_pending[i].used) continue;
        if (memcmp(s_pending[i].pledge_eui64, pledge_eui64, 8) != 0) continue;
        if (now - s_pending[i].last_seen_us > (int64_t)COJP_PENDING_TTL_US) {
            s_pending[i].used = false;
            return NULL;
        }
        return &s_pending[i];
    }
    return NULL;
}
