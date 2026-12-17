// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The developer's app in a web page: not there — a page cannot build the
 * developer's code (eng_app.c is the command line's). */

#include <errno.h>

#include "eng_priv.h"

int app_load(const char *path)
{
	(void)path;
	return -ENOTSUP;
}

int app_add(struct eng_node *nd)
{
	(void)nd;
	return -ENOTSUP;
}

int app_power(struct eng_node *nd, bool on)
{
	(void)nd;
	(void)on;
	return -ENOTSUP;
}

int app_input(struct eng_node *nd, const char *pin, int value)
{
	(void)nd;
	(void)pin;
	(void)value;
	return -ENOTSUP;
}

void app_reset(void)
{
}

void app_post(void *ctx, const struct onrp_node_evt *e)
{
	(void)ctx;
	(void)e;
}

void app_wake(void *user, int node)
{
	(void)user;
	(void)node;
}
