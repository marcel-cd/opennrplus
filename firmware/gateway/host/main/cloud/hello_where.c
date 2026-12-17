// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_where.c
 * @brief  Where a hello goes (the order of hello.h), and one round of
 *         asking there.
 */
#include "hello.h"
#include "hello_priv.h"

#include <string.h>

#include "discover.h"
#include "freertos/FreeRTOS.h"
#include "identity.h"
#include "sdkconfig.h"

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_url[CLOUD_URL_MAX]; /* the cloud last said hello to */
/* The cloud found in the LAN ("": look for one), and which of its
 * addresses is tried. The hello task's own. */
static char s_lan_url[CLOUD_URL_MAX];
static unsigned int s_lan_turn;

void hello_cloud_url(char *out, size_t cap)
{
	char url[CLOUD_URL_MAX];

	taskENTER_CRITICAL(&s_mux);
	memcpy(url, s_url, sizeof(url));
	taskEXIT_CRITICAL(&s_mux);
	strlcpy(out, url, cap);
}

/* The built-in cloud, else the one in the LAN. HELLO_AT_NONE: no cloud
 * answered in the LAN. */
static hello_at_t usual(char *url)
{
	if (strlen(CONFIG_ONRP_CLOUD_URL) > 0 &&
	    cloud_url_normalise(CONFIG_ONRP_CLOUD_URL, url, CLOUD_URL_MAX) == ESP_OK) {
		return HELLO_AT_BUILT_IN;
	}
	if (s_lan_url[0] == '\0' &&
	    discover_cloud(s_lan_url, sizeof(s_lan_url), s_lan_turn) != ESP_OK) {
		s_lan_url[0] = '\0';
		return HELLO_AT_NONE;
	}
	strlcpy(url, s_lan_url, CLOUD_URL_MAX);
	return HELLO_AT_LAN;
}

/* One hello; the address of an "added" is the cloud's from now on. */
static hello_answer_t ask_at(hello_ask_t *ask, hello_round_t *r, hello_at_t at, const char *url,
                             const char *code)
{
	char own[CLOUD_URL_MAX] = "";

	r->at = at;
	strlcpy(r->url, url, sizeof(r->url));
	cloud_url_host(url, r->host, sizeof(r->host));
	taskENTER_CRITICAL(&s_mux);
	memcpy(s_url, r->url, sizeof(s_url));
	taskEXIT_CRITICAL(&s_mux);
	if (at == HELLO_AT_PAIR) {
		hello_state_set(HELLO_PAIRING, r->host);
	}
	r->answer = hello_ask(ask, url, code);
	if ((r->answer == HELLO_ANSWER_ADDED || r->answer == HELLO_ANSWER_SAME) &&
	    (identity_get_cloud_url(own, sizeof(own)) != ESP_OK || strcmp(own, url) != 0)) {
		(void)identity_set_cloud_url(url);
	}
	return r->answer;
}

void hello_round(hello_ask_t *ask, bool with_pair, hello_round_t *r)
{
	char url[CLOUD_URL_MAX];
	char own[CLOUD_URL_MAX] = "";
	char code[HELLO_CODE_MAX] = "";

	memset(r, 0, sizeof(*r)); /* nobody asked, no answer */
	if (with_pair && hello_pair_get(url, code)) {
		/* What a person typed: asked alone, and kept until the cloud
		 * took or refused the code (a replaced board tries it again
		 * with the network it makes). */
		if (ask_at(ask, r, HELLO_AT_PAIR, url, code) != HELLO_ANSWER_NONE &&
		    r->answer != HELLO_ANSWER_PENDING && r->answer != HELLO_ANSWER_REPLACED) {
			hello_pair_drop(url, code);
		}
		memset(code, 0, sizeof(code));
		return;
	}
	if (identity_get_cloud_url(own, sizeof(own)) == ESP_OK && own[0] != '\0' &&
	    ask_at(ask, r, HELLO_AT_OWN, own, "") != HELLO_ANSWER_NONE) {
		return;
	}

	hello_at_t at = usual(url);

	if (at == HELLO_AT_NONE || strcmp(url, own) == 0) {
		return; /* nobody else to ask: r is its own cloud's silence, or nobody */
	}
	if (ask_at(ask, r, at, url, "") == HELLO_ANSWER_NONE && at == HELLO_AT_LAN) {
		/* The cloud may have moved, or this is not the address to
		 * reach it at: look again, try its next one. */
		s_lan_url[0] = '\0';
		s_lan_turn++;
	}
}
