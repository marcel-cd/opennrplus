// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file slip_test.c
 * @brief `X` test frames (doc/gateway/host-link.org): answer the radio's
 *        echo requests, count echo replies.
 */

#include "slip_priv.h"

#include <string.h>

#define TEST_ECHO_REQ  0x01u
#define TEST_ECHO_REP  0x02u

/* The reply goes out from slip_rx; the UART TX ring (2.5 KB) absorbs it. */
static void
on_test_frame(const uint8_t *payload, size_t len, void *user)
{
    (void)user;
    if (len < 1) {
        return;
    }
    if (payload[0] == TEST_ECHO_REQ) {
        static uint8_t reply[SLIP_RX_FRAME_MAX];
        if (len + 1 > sizeof(reply)) {
            return;
        }
        reply[0] = 'X';
        memcpy(&reply[1], payload, len);
        reply[1] = TEST_ECHO_REP;
        (void)slip_bridge_send(reply, len + 1);
    } else if (payload[0] == TEST_ECHO_REP) {
        atomic_fetch_add(&slip_cnt.echo_replies, 1);
    }
}

void
slip_test_init(void)
{
    (void)slip_bridge_register_app_handler('X', on_test_frame, NULL);
}
