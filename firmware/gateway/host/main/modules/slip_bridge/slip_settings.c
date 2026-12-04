// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_settings.c
 * @brief What the radio was built with (plan 4.10b,
 *        doc/gateway/host-link.org): `!S index(1) total(1) part[]` — an
 *        encoded onrp.settings.Settings each, handed on unread
 *        (gw_settings.c concatenates them).
 */

#include "slip_priv.h"

static slip_bridge_settings_cb_t s_cb;

void slip_bridge_on_settings(slip_bridge_settings_cb_t cb)
{
    s_cb = cb;
}

void slip_settings_on_frame(const uint8_t *f, size_t len)
{
    slip_bridge_settings_cb_t cb = s_cb;

    if (len >= 4 && f[2] < f[3] && cb != NULL) {
        cb(f[2], f[3], &f[4], len - 4);
    }
}
