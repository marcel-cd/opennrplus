// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* setup_page internals shared by its files (not an API). */

#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

/* The page as the answer to a request (setup_page_html.c). `note`: a
 * sentence about the form just sent, NULL none. */
esp_err_t setup_page_send(httpd_req_t *req, const char *note);
