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

/* The cloud found in the LAN gives no answer: look again, and try its
 * next address. */
static void forget_lan(void)
{
	s_lan_url[0] = '\0';
	s_lan_turn++;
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

/* The address of an "added" is the cloud's from now on. But the answer
 * proves no address: the certificate in it is no secret. So one found in
 * the LAN does not take the place of one that the LAN could not give back
 * — given by a person with a pairing code, or an https one: that cloud
 * is asked first again the next time, and corrects what a stranger's
 * answer changed. */
static void keep_address(hello_at_t at, const char *url)
{
	char own[CLOUD_URL_MAX] = "";
	bool has = identity_get_cloud_url(own, sizeof(own)) == ESP_OK && own[0] != '\0';

	if ((has && strcmp(own, url) == 0) ||
	    (has && at == HELLO_AT_LAN && (cloud_url_is_https(own) || identity_cloud_url_given()))) {
		return;
	}
	(void)identity_set_cloud_url(url, at == HELLO_AT_PAIR);
}

/* One hello, and what its answer means for the addresses. */
static hello_answer_t ask_at(hello_ask_t *ask, hello_round_t *r, hello_at_t at, const char *url,
                             const char *code)
{
	/* Named by a person or the maker, not found in the LAN. */
	bool chosen = at == HELLO_AT_PAIR || at == HELLO_AT_ACCEPTED || at == HELLO_AT_BUILT_IN;

	r->at = at;
	strlcpy(r->url, url, sizeof(r->url));
	cloud_url_host(url, r->host, sizeof(r->host));
	taskENTER_CRITICAL(&s_mux);
	memcpy(s_url, r->url, sizeof(s_url));
	taskEXIT_CRITICAL(&s_mux);
	if (at == HELLO_AT_PAIR) {
		hello_state_set(HELLO_PAIRING, r->host);
	} else if (at == HELLO_AT_ACCEPTED) {
		hello_state_set(HELLO_ACCEPTED, r->host);
	}
	r->answer = hello_ask(ask, url, code, chosen);
	if (r->answer == HELLO_ANSWER_ADDED || r->answer == HELLO_ANSWER_SAME) {
		keep_address(at, url);
		hello_offer_clear(); /* used up */
	} else if (r->answer != HELLO_ANSWER_NONE) {
		hello_offer_set(r->answer == HELLO_ANSWER_OFFER ? url : "");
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
	if (with_pair && hello_accepted_get(url) &&
	    ask_at(ask, r, HELLO_AT_ACCEPTED, url, "") != HELLO_ANSWER_NONE) {
		return;
	}
	if (identity_get_cloud_url(own, sizeof(own)) == ESP_OK && own[0] != '\0' &&
	    ask_at(ask, r, HELLO_AT_OWN, own, "") != HELLO_ANSWER_NONE) {
		return;
	}
	/* Whoever was asked so far is silent. Was it found in the LAN, it may
	 * have another address there by now. */
	if (s_lan_url[0] != '\0' && strcmp(s_lan_url, r->url) == 0) {
		forget_lan();
	}

	hello_at_t at = usual(url);

	if (at == HELLO_AT_NONE || strcmp(url, r->url) == 0) {
		return; /* nobody else to ask: r is that silence, or nobody */
	}
	if (ask_at(ask, r, at, url, "") == HELLO_ANSWER_NONE && at == HELLO_AT_LAN) {
		/* The cloud may have moved, or this is not the address to
		 * reach it at: look again, try its next one. */
		forget_lan();
	}
}
