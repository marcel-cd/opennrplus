// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* hello_script — see hello_script.h. Stands in for what the tested
 * files call: the hello (hello_ask.c), the pairing code (hello_pair.c),
 * the state (hello_state.c), hello_unlisted() and hello_replaced()
 * (hello.c), the LAN (discover.c), what is on file (identity.c), the
 * bus, the clock and the network. */

#include "hello_script.h"

#include <assert.h>
#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "discover.h"
#include "esp_timer.h"
#include "hello.h"
#include "identity.h"
#include "modules/net/net.h"

script_seen_t seen;

static struct {
	const char *url;
	hello_answer_t answer;
} s_clouds[SCRIPT_CLOUDS];
static const char *s_lan[2];
static bool s_net;
static bool s_enrolled, s_pin;
static int64_t s_now_us;
static struct {
	char url[CLOUD_URL_MAX];
	char code[HELLO_CODE_MAX];
} s_pair;

void script_reset(const char *own)
{
	hello_round_t r;

	/* hello_where.c remembers the cloud it found in the LAN until that
	 * one gives no answer: a round with nobody there makes it forget,
	 * so every case starts with a look. */
	memset(s_clouds, 0, sizeof(s_clouds));
	memset(&s_pair, 0, sizeof(s_pair));
	memset(&seen, 0, sizeof(seen));
	s_lan[0] = s_lan[1] = "http://192.0.2.1:1/api";
	hello_round(NULL, false, &r);
	assert(r.answer == HELLO_ANSWER_NONE);

	hello_offer_clear();
	memset(&seen, 0, sizeof(seen));
	strlcpy(seen.own, own, sizeof(seen.own));
	s_lan[0] = s_lan[1] = NULL;
	s_net = true;
	s_enrolled = s_pin = false;
}

void script_own_given(void)
{
	seen.own_given = true;
}

void script_belongs(bool enrolled, bool pin)
{
	s_enrolled = enrolled;
	s_pin = pin;
}

void script_later(int64_t seconds)
{
	s_now_us += seconds * 1000000;
}

void script_cloud(const char *url, hello_answer_t answer)
{
	for (int i = 0; i < SCRIPT_CLOUDS; i++) {
		if (s_clouds[i].url == NULL || strcmp(s_clouds[i].url, url) == 0) {
			s_clouds[i].url = url;
			s_clouds[i].answer = answer;
			return;
		}
	}
	assert(!"more clouds than a case has room for");
}

void script_lan(const char *even, const char *odd)
{
	s_lan[0] = even;
	s_lan[1] = odd;
}

void script_pair(const char *url, const char *code)
{
	strlcpy(s_pair.url, url, sizeof(s_pair.url));
	strlcpy(s_pair.code, code, sizeof(s_pair.code));
}

void script_net(bool up)
{
	s_net = up;
}

bool script_asked(int i, const char *url)
{
	return i < seen.n_asked && strcmp(seen.asked[i], url) == 0;
}

/* ---- what the tested files call ---- */

hello_answer_t hello_ask(hello_ask_t *a, const char *url, const char *code, bool chosen)
{
	(void)a;
	seen.chosen = chosen;
	assert(seen.n_asked < SCRIPT_ASKS);
	strlcpy(seen.asked[seen.n_asked++], url, CLOUD_URL_MAX);
	strlcpy(seen.code, code, sizeof(seen.code));
	for (int i = 0; i < SCRIPT_CLOUDS; i++) {
		if (s_clouds[i].url != NULL && strcmp(s_clouds[i].url, url) == 0) {
			return s_clouds[i].answer == HELLO_ANSWER_OFFER && chosen
			               ? HELLO_ANSWER_ADDED
			               : s_clouds[i].answer;
		}
	}
	return HELLO_ANSWER_NONE; /* nobody there */
}

void hello_kick(void)
{
	seen.kicked++;
}

int64_t esp_timer_get_time(void)
{
	return s_now_us;
}

bool identity_is_enrolled(void)
{
	return s_enrolled;
}

bool identity_has_pin(void)
{
	return s_pin;
}

bool identity_cloud_url_given(void)
{
	return seen.own_given;
}

bool hello_pair_get(char *url, char *code)
{
	if (s_pair.url[0] == '\0') {
		return false;
	}
	strlcpy(url, s_pair.url, CLOUD_URL_MAX);
	strlcpy(code, s_pair.code, HELLO_CODE_MAX);
	return true;
}

void hello_pair_clear(void)
{
	memset(&s_pair, 0, sizeof(s_pair));
}

void hello_pair_drop(const char *url, const char *code)
{
	(void)url;
	(void)code;
	seen.pair_dropped++;
	memset(&s_pair, 0, sizeof(s_pair));
}

void hello_state_set(hello_state_t st, const char *host)
{
	seen.state = st;
	strlcpy(seen.state_host, host, sizeof(seen.state_host));
}

void hello_unlisted(const char *host)
{
	seen.unlisted++;
	strlcpy(seen.unlisted_host, host, sizeof(seen.unlisted_host));
}

void hello_replaced(const char *host)
{
	seen.replaced++;
	strlcpy(seen.replaced_host, host, sizeof(seen.replaced_host));
}

esp_err_t discover_cloud(char *url, size_t cap, unsigned int turn)
{
	seen.looks++;
	if (s_lan[turn % 2U] == NULL) {
		return ESP_ERR_NOT_FOUND;
	}
	strlcpy(url, s_lan[turn % 2U], cap);
	return ESP_OK;
}

esp_err_t identity_get_cloud_url(char *out, size_t out_size)
{
	strlcpy(out, seen.own, out_size);
	return ESP_OK;
}

esp_err_t identity_set_cloud_url(const char *url, bool given)
{
	strlcpy(seen.own, url, sizeof(seen.own));
	seen.own_given = given;
	return ESP_OK;
}

int tyBusPublish(const char *event, void *data, size_t len)
{
	(void)data;
	(void)len;
	assert(event == CLOUD_EVENT_ENROLLED); /* the only one these files publish */
	seen.enrolled++;
	return 0;
}

bool net_is_up(void)
{
	return s_net;
}
