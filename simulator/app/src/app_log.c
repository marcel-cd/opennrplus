// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The log of an app in the simulator (<zephyr/logging/log.h>, printk): a
 * line to the engine, which writes it as an event of the node. */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>

#include "app_priv.h"

#define LINE 200
#define HEX_MAX 64U /* octets of a hex dump */

static void say(int level, const char *module, const char *fmt, va_list ap)
{
	char line[LINE];
	size_t n;

	(void)vsnprintf(line, sizeof(line), fmt, ap);
	n = strlen(line);
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
		line[--n] = '\0';
	}
	z_sim_host->log(z_sim_host->ctx, level, module, line);
}

void z_sim_log(int level, const char *module, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	say(level, module, fmt, ap);
	va_end(ap);
}

void z_sim_log_hex(int level, const char *module, const void *data, size_t len,
		   const char *what)
{
	char line[LINE];
	const uint8_t *p = data;
	size_t k = (size_t)snprintf(line, sizeof(line), "%s:", what);

	for (size_t i = 0; i < len && i < HEX_MAX && k + 4U < sizeof(line); i++) {
		k += (size_t)snprintf(&line[k], sizeof(line) - k, " %02x", p[i]);
	}
	if (len > HEX_MAX && k + 4U < sizeof(line)) {
		(void)snprintf(&line[k], sizeof(line) - k, " …");
	}
	z_sim_host->log(z_sim_host->ctx, level, module, line);
}

void printk(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	say(LOG_LEVEL_INF, "printk", fmt, ap);
	va_end(ap);
}
