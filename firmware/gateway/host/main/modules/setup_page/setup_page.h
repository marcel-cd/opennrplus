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
 * cloud in the LAN that waits to be accepted (hello_accept()) and a form
 * for a cloud's address and a pairing code (hello_pair()); while it
 * belongs to a cloud — with a certificate, or one that no longer lists
 * it — a button to leave it (hello_forget()). No server runs, and none
 * of its memory is taken, while the page is closed.
 *
 * It is plain HTTP without a login: every device in the LAN can read it
 * while it is open. So it answers only requests made to this gateway's
 * own address or name, and what a form asks for happens only after short
 * presses of the gateway's button, as many as the browser that asked is
 * told: a person at the gateway, who wants just that.
 */
#ifndef MOD_SETUP_PAGE_H
#define MOD_SETUP_PAGE_H

#include <stdbool.h>

#include "esp_err.h"

/* Follows BUTTON_EVENT_HELD and BUTTON_EVENT_SHORT. */
esp_err_t setup_page_init(void);

/* The gateway's button went down. true: an action on the page waits, so
 * the page counts the presses first; one alone opens joining a moment
 * later. Any task. */
bool setup_page_claims_press(void);

#endif /* MOD_SETUP_PAGE_H */
