// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   page_conn.h
 * @brief  How long one connection may keep the setup page's server busy:
 *         the rule, without the sockets.
 *
 * The server has one task, and its timeouts count from the last octet:
 * whoever sends one every few seconds would hold it for hours, and with
 * it the confirmed action that waits for its turn. So a connection has
 * PAGE_CONN_US from its first octet, for its request and the answer (a
 * browser makes a new one for the next), and none once the page closes.
 *
 * Plain C: the caller brings the time and is the only task here.
 */
#ifndef SETUP_PAGE_CONN_H
#define SETUP_PAGE_CONN_H

#include <stdbool.h>
#include <stdint.h>

#define PAGE_CONN_MAX 3U /* open at a time */
#define PAGE_CONN_US  (30LL * 1000000LL)

typedef struct {
	struct {
		bool used;
		int fd;
		int64_t since_us; /* 0: nothing came yet */
	} c[PAGE_CONN_MAX];
} page_conn_t;

/* A new connection. false: there is no place, it must go. */
bool page_conn_open(page_conn_t *p, int fd);
void page_conn_close(page_conn_t *p, int fd);

/* It wants to read or to send now. false: its time is over, or it is not
 * one of ours. */
bool page_conn_may(page_conn_t *p, int fd, int64_t now);

#endif /* SETUP_PAGE_CONN_H */
