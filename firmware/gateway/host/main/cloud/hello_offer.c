// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_offer.c
 * @brief  A cloud found in the LAN wants to add a gateway that runs a
 *         network with nodes: its offer, and a person's word for it.
 *
 * Whoever adds the gateway gets its network's keys, and any device in
 * the LAN can announce a cloud. So the hello task only notes the offer
 * (the cloud's address), and a person at the gateway accepts it: on the
 * setup page, confirmed with the button, or in the shell. The word is
 * for that address alone; the next hellos go there. It is used up by
 * the adding and ends after ACCEPT_US. All of it in RAM: a restart
 * forgets it, and the cloud's next answer is an offer again.
 */
#include "hello.h"
#include "hello_priv.h"

#include <string.h>

#include "cloud_url.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "identity.h"

static const char *TAG = "cloud.hello";

/* How long a person's word for a cloud counts. */
#define ACCEPT_US (10LL * 60LL * 1000000LL)

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
	char offered[CLOUD_URL_MAX];  /* "": none */
	char accepted[CLOUD_URL_MAX]; /* "": none */
	int64_t until_us;             /* the word for it ends */
} s_offer;

void hello_offer_set(const char *url)
{
	taskENTER_CRITICAL(&s_mux);
	strlcpy(s_offer.offered, url, sizeof(s_offer.offered));
	taskEXIT_CRITICAL(&s_mux);
}

bool hello_offer(char *url, size_t cap)
{
	char at[CLOUD_URL_MAX];

	taskENTER_CRITICAL(&s_mux);
	memcpy(at, s_offer.offered, sizeof(at));
	taskEXIT_CRITICAL(&s_mux);
	strlcpy(url, at, cap);
	return at[0] != '\0';
}

esp_err_t hello_accept(const char *address)
{
	char url[CLOUD_URL_MAX];
	char host[CLOUD_HOST_MAX];

	if (address == NULL || cloud_url_normalise(address, url, sizeof(url)) != ESP_OK) {
		return ESP_ERR_INVALID_ARG;
	}
	if (identity_is_enrolled() || identity_has_pin()) {
		return ESP_ERR_INVALID_STATE;
	}
	taskENTER_CRITICAL(&s_mux);
	strlcpy(s_offer.accepted, url, sizeof(s_offer.accepted));
	s_offer.until_us = esp_timer_get_time() + ACCEPT_US;
	s_offer.offered[0] = '\0';
	taskEXIT_CRITICAL(&s_mux);
	hello_pair_clear(); /* an address that never answered: the last word counts */
	ESP_LOGW(TAG, "accepted at this gateway: the cloud at %s may add it, for ten minutes", url);
	cloud_url_host(url, host, sizeof(host));
	hello_state_set(HELLO_ACCEPTED, host); /* for the page shown next */
	hello_kick();
	return ESP_OK;
}

bool hello_accepted_get(char *url)
{
	int64_t now = esp_timer_get_time();

	taskENTER_CRITICAL(&s_mux);
	if (now >= s_offer.until_us) {
		s_offer.accepted[0] = '\0';
	}
	strlcpy(url, s_offer.accepted, sizeof(s_offer.accepted));
	taskEXIT_CRITICAL(&s_mux);
	return url[0] != '\0';
}

void hello_offer_clear(void)
{
	taskENTER_CRITICAL(&s_mux);
	memset(&s_offer, 0, sizeof(s_offer));
	taskEXIT_CRITICAL(&s_mux);
}
