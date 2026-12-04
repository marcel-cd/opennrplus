// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_diag.c
 * @brief Diagnostics on the radio link (plan 6.2,
 *        doc/gateway/host-link.org): `?D seq(4)` asks the radio for a
 *        round, it answers one `!D seq(4) report[]` per section — an
 *        encoded onrp.diag.Report, handed on unread (gw_diag.c).
 */

#include "slip_priv.h"

static slip_bridge_diag_cb_t s_cb;

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

void slip_bridge_on_diag(slip_bridge_diag_cb_t cb)
{
    s_cb = cb;
}

void slip_diag_on_frame(const uint8_t *f, size_t len)
{
    slip_bridge_diag_cb_t cb = s_cb;

    if (len >= 6 && cb != NULL) {
        cb(le32(&f[2]), &f[6], len - 6);
    }
}

esp_err_t slip_bridge_send_diag_query(uint32_t seq)
{
    const uint8_t q[] = {'?', 'D', (uint8_t)seq, (uint8_t)(seq >> 8), (uint8_t)(seq >> 16),
                         (uint8_t)(seq >> 24)};

    return slip_bridge_send(q, sizeof(q));
}
