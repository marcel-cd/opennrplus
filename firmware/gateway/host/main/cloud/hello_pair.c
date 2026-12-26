// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_pair.c
 * @brief  The address and the pairing code a person gave (the setup
 *         page's form, the shell's `cloud pair`): in RAM until the
 *         cloud took or refused the code, never in the log.
 */
#include "hello.h"
#include "hello_priv.h"

#include <ctype.h>
#include <string.h>

#include "cloud_url.h"
#include "freertos/FreeRTOS.h"
#include "identity.h"
#include "modules/net/net.h"

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
	char url[CLOUD_URL_MAX]; /* "": none */
	char code[HELLO_CODE_MAX];
} s_pair;

/* The two as typed into url (CLOUD_URL_MAX) and c (HELLO_CODE_MAX). */
static esp_err_t parse(const char *address, const char *code, char *url, char *c)
{
	size_t n = 0;

	if (address == NULL || code == NULL ||
	    cloud_url_normalise(address, url, CLOUD_URL_MAX) != ESP_OK) {
		return ESP_ERR_INVALID_ARG;
	}
	/* As typed: case, blanks and the dash do not matter to the cloud;
	 * without them the code fits the request. */
	for (; *code != '\0'; code++) {
		if (!isalnum((unsigned char)*code)) {
			continue;
		}
		if (n + 1U >= HELLO_CODE_MAX) {
			return ESP_ERR_INVALID_ARG;
		}
		c[n++] = (char)toupper((unsigned char)*code);
	}
	c[n] = '\0';
	if (n == 0U) {
		return ESP_ERR_INVALID_ARG;
	}
	return identity_is_enrolled() ? ESP_ERR_INVALID_STATE : ESP_OK;
}

esp_err_t hello_pair_check(const char *address, const char *code)
{
	char url[CLOUD_URL_MAX];
	char c[HELLO_CODE_MAX];
	esp_err_t err = parse(address, code, url, c);

	memset(c, 0, sizeof(c));
	return err;
}

esp_err_t hello_pair(const char *address, const char *code)
{
	char url[CLOUD_URL_MAX];
	char host[CLOUD_HOST_MAX];
	char c[HELLO_CODE_MAX];
	esp_err_t err = parse(address, code, url, c);

	if (err != ESP_OK) {
		memset(c, 0, sizeof(c));
		return err;
	}
	if (identity_has_pin()) {
		/* It belonged to a cloud that no longer lists it: a pairing
		 * code typed here is a person's word to let that one go. */
		hello_forget();
	}
	taskENTER_CRITICAL(&s_mux);
	strlcpy(s_pair.url, url, sizeof(s_pair.url));
	strlcpy(s_pair.code, c, sizeof(s_pair.code));
	taskEXIT_CRITICAL(&s_mux);
	memset(c, 0, sizeof(c));
	if (net_is_up()) {
		cloud_url_host(url, host, sizeof(host));
		hello_state_set(HELLO_PAIRING, host); /* for the page shown next */
	}
	hello_kick();
	return ESP_OK;
}

bool hello_pair_get(char *url, char *code)
{
	taskENTER_CRITICAL(&s_mux);
	bool waiting = s_pair.url[0] != '\0';

	if (waiting) {
		strlcpy(url, s_pair.url, sizeof(s_pair.url));
		strlcpy(code, s_pair.code, sizeof(s_pair.code));
	}
	taskEXIT_CRITICAL(&s_mux);
	return waiting;
}

void hello_pair_drop(const char *url, const char *code)
{
	taskENTER_CRITICAL(&s_mux);
	if (strcmp(s_pair.url, url) == 0 && strcmp(s_pair.code, code) == 0) {
		memset(&s_pair, 0, sizeof(s_pair));
	}
	taskEXIT_CRITICAL(&s_mux);
}

void hello_pair_clear(void)
{
	taskENTER_CRITICAL(&s_mux);
	memset(&s_pair, 0, sizeof(s_pair));
	taskEXIT_CRITICAL(&s_mux);
}
