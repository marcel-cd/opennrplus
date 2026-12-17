// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page.h
 * @brief  The gateway's setup page (rule G1, "Pairing code"): one page
 *         on port 80, open for ten minutes after its button was held
 *         for 3 seconds.
 *
 * http://onrp-gw-xxxxxx.local/ shows the gateway's fingerprint and what
 * it is doing about its cloud, and — while it has no certificate — a
 * form for a cloud's address and a pairing code (hello_pair()); while
 * it belongs to a cloud — with a certificate, or one that no longer
 * lists it — a button to leave it (hello_forget()). No server runs,
 * and none of its memory is taken, while the page is closed.
 */
#ifndef MOD_SETUP_PAGE_H
#define MOD_SETUP_PAGE_H

#include "esp_err.h"

/* Follows BUTTON_EVENT_HELD. */
esp_err_t setup_page_init(void);

#endif /* MOD_SETUP_PAGE_H */
