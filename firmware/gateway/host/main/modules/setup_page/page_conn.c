// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   page_conn.c
 */
#include "page_conn.h"

#include <stddef.h>
#include <string.h>

bool page_conn_open(page_conn_t *p, int fd)
{
	page_conn_close(p, fd); /* a number that is used again */
	for (size_t i = 0; i < PAGE_CONN_MAX; i++) {
		if (!p->c[i].used) {
			p->c[i].used = true;
			p->c[i].fd = fd;
			p->c[i].since_us = 0;
			return true;
		}
	}
	return false;
}

void page_conn_close(page_conn_t *p, int fd)
{
	for (size_t i = 0; i < PAGE_CONN_MAX; i++) {
		if (p->c[i].used && p->c[i].fd == fd) {
			memset(&p->c[i], 0, sizeof(p->c[i]));
		}
	}
}

bool page_conn_may(page_conn_t *p, int fd, int64_t now)
{
	for (size_t i = 0; i < PAGE_CONN_MAX; i++) {
		if (p->c[i].used && p->c[i].fd == fd) {
			if (p->c[i].since_us == 0) {
				p->c[i].since_us = now;
			}
			return now - p->c[i].since_us < PAGE_CONN_US;
		}
	}
	return false;
}
