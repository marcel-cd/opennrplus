// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   page_guard.h
 * @brief  Whether a request to the setup page was meant for this gateway
 *         and comes from its own page. Plain C: the request's headers as
 *         text, no server.
 */
#ifndef SETUP_PAGE_GUARD_H
#define SETUP_PAGE_GUARD_H

#include <stdbool.h>

/**
 * The Host header names this gateway: its IP address, its name or
 * <name>.local, with ":80" or without a port, in any case. NULL (none
 * was sent), "" and everything else: false. A web site that points its
 * own name to the gateway's address (DNS rebinding) has the browser send
 * that name here, and gets nothing.
 *
 * ip: "192.168.1.59", or an IPv6 address in brackets; name:
 * "onrp-gw-xxxxxx". "" matches nothing.
 */
bool page_guard_host(const char *host, const char *ip, const char *name);

/**
 * A form's Origin header is the address this page was asked at (host,
 * the Host header). NULL, none sent: true — a browser sends one with
 * every form of another site.
 */
bool page_guard_origin(const char *origin, const char *host);

#endif /* SETUP_PAGE_GUARD_H */
