// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   setup_page_conn.c
 * @brief  The setup page's connections, each with an end to its time
 *         (page_conn.h): every read and every write of the server goes
 *         through here. On the server's task, but for
 *         setup_page_conn_closing().
 */
#include "setup_page_priv.h"

#include <errno.h>
#include <stdatomic.h>
#include <unistd.h>

#include "esp_timer.h"
#include "lwip/sockets.h"
#include "page_conn.h"

_Static_assert(PAGE_CONN_MAX == SETUP_PAGE_SOCKETS, "a place for each");

static page_conn_t s_conn;
static atomic_bool s_closing;

static bool may(int fd)
{
	return !atomic_load(&s_closing) && page_conn_may(&s_conn, fd, esp_timer_get_time());
}

static int result(int n)
{
	return n >= 0 ? n
	       : errno == EAGAIN || errno == EINTR ? HTTPD_SOCK_ERR_TIMEOUT
						   : HTTPD_SOCK_ERR_FAIL;
}

static int on_recv(httpd_handle_t hd, int fd, char *buf, size_t len, int flags)
{
	(void)hd;
	return buf != NULL && may(fd) ? result(recv(fd, buf, len, flags)) : HTTPD_SOCK_ERR_FAIL;
}

static int on_send(httpd_handle_t hd, int fd, const char *buf, size_t len, int flags)
{
	(void)hd;
	return buf != NULL && may(fd) ? result(send(fd, buf, len, flags)) : HTTPD_SOCK_ERR_FAIL;
}

esp_err_t setup_page_conn_open(httpd_handle_t hd, int fd)
{
	esp_err_t err = page_conn_open(&s_conn, fd) ? ESP_OK : ESP_ERR_NO_MEM;

	err = err == ESP_OK ? httpd_sess_set_recv_override(hd, fd, on_recv) : err;
	return err == ESP_OK ? httpd_sess_set_send_override(hd, fd, on_send) : err;
}

void setup_page_conn_close(httpd_handle_t hd, int fd)
{
	(void)hd;
	page_conn_close(&s_conn, fd);
	close(fd);
}

void setup_page_conn_closing(bool closing)
{
	atomic_store(&s_closing, closing);
}
