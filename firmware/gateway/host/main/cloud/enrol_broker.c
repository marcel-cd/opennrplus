// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol_broker.c
 * @brief  Whether a broker's address from a cloud's answer is one the
 *         MQTT client can be built with (mqtt_cfg.c makes
 *         "mqtts://<host>:<port>" of it).
 *
 * The answer comes from the network, and nothing signs this part of it.
 * With a host the client cannot parse there would be no client at all:
 * nothing that fails, so nothing that makes the gateway ask its cloud
 * again (standing.c).
 */
#include "enrol.h"

#include <ctype.h>
#include <string.h>

/* An IPv6 address as a URI has it: "[", hex digits, ":" and ".", "]". */
static bool bracketed(const char *host, size_t len)
{
	if (len < 4U || host[len - 1U] != ']') {
		return false;
	}
	for (size_t i = 1; i + 1U < len; i++) {
		if (!isxdigit((unsigned char)host[i]) && host[i] != ':' && host[i] != '.') {
			return false;
		}
	}
	return memchr(host, ':', len) != NULL;
}

bool enrol_broker_ok(const char *host, uint32_t port)
{
	size_t len = host != NULL ? strlen(host) : 0U;

	if (len == 0U || port == 0U || port > UINT16_MAX) {
		return false;
	}
	if (host[0] == '[') {
		return bracketed(host, len);
	}
	for (size_t i = 0; i < len; i++) {
		if (!isalnum((unsigned char)host[i]) &&
		    (i == 0U || strchr(".-_", host[i]) == NULL)) {
			return false;
		}
	}
	return true;
}
