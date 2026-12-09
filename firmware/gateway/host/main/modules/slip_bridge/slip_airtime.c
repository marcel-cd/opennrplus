// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_airtime.c
 * @brief The radio's `!A`: its airtime profiles (plan 4.7,
 *        doc/gateway/host-link.org) — the stack's default and the
 *        network app's, with their links and tunable fields; the
 *        configuration sets them by the profile's id (plan 4.5d-3a), name
 *        and label are for people. Kept for the gateway status
 *        (gw_status.c), which takes them to the cloud.
 *
 * `!A` count(1) { id(1) name_len(1) name label_len(1) label tunable(1)
 *                 repetition(1) length(1) listen_every(1) always_listen(1) } × count
 */

#include "slip_priv.h"

#include <string.h>

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static slip_airtime_profile_t s_pol[SLIP_AIRTIME_MAX];
static unsigned s_count;
static uint32_t s_gen;

/* A string of the frame into dst (cap with its NUL); false if it does
 * not fit the frame or dst. */
static bool str(const uint8_t *f, size_t len, size_t *pos, char *dst, size_t cap)
{
    if (*pos >= len) {
        return false;
    }
    size_t n = f[(*pos)++];
    if (n == 0 || n >= cap || *pos + n > len) {
        return false;
    }
    memcpy(dst, &f[*pos], n);
    dst[n] = '\0';
    *pos += n;
    return true;
}

void slip_airtime_on_frame(const uint8_t *f, size_t len)
{
    slip_airtime_profile_t pol[SLIP_AIRTIME_MAX];
    size_t pos = 3;

    if (len < 3 || f[2] > SLIP_AIRTIME_MAX) {
        return;
    }
    unsigned n = f[2];
    memset(pol, 0, sizeof(pol));
    for (unsigned i = 0; i < n; i++) {
        slip_airtime_profile_t *p = &pol[i];
        if (pos >= len) {
            return;
        }
        p->id = f[pos++];
        if (!str(f, len, &pos, p->name, sizeof(p->name)) ||
            !str(f, len, &pos, p->label, sizeof(p->label)) || pos + 5 > len) {
            return; /* malformed: the last good report stays */
        }
        p->tunable = f[pos++];
        p->repetition = f[pos++];
        p->length = f[pos++];
        p->listen_every = f[pos++];
        p->always_listen = f[pos++] != 0;
    }
    portENTER_CRITICAL(&s_mux);
    memcpy(s_pol, pol, sizeof(pol));
    s_count = n;
    s_gen++;
    portEXIT_CRITICAL(&s_mux);
}

unsigned slip_bridge_airtime(slip_airtime_profile_t out[SLIP_AIRTIME_MAX], uint32_t *gen)
{
    portENTER_CRITICAL(&s_mux);
    unsigned n = s_count;
    if (out != NULL) {
        memcpy(out, s_pol, sizeof(s_pol));
    }
    if (gen != NULL) {
        *gen = s_gen;
    }
    portEXIT_CRITICAL(&s_mux);
    return n;
}
