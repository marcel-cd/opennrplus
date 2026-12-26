// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/hello_offer.c: a cloud's offer and a person's word for it — for
 * which address it counts, how long, and who cannot give it. The world:
 * hello_script.c; the word in a round of asking: t_round.c. */

#include <string.h>

#include "check.h"
#include "hello.h"
#include "hello_script.h"

int main(void)
{
	char url[CLOUD_URL_MAX];

	CASE("no offer, no word");
	script_reset("");
	CHECK(!hello_offer(url, sizeof(url)) && url[0] == '\0');
	CHECK(!hello_accepted_get(url) && url[0] == '\0');

	CASE("an offer is no word: it can be shown, nobody has accepted it");
	hello_offer_set(LAN);
	CHECK(hello_offer(url, sizeof(url)) && strcmp(url, LAN) == 0);
	CHECK(!hello_accepted_get(url));

	CASE("accepted: the address counts, the offer is answered, the hello task is woken");
	CHECK(hello_accept(LAN) == ESP_OK && seen.kicked == 1);
	CHECK(hello_accepted_get(url) && strcmp(url, LAN) == 0);
	CHECK(!hello_offer(url, sizeof(url)));
	CHECK(seen.state == HELLO_ACCEPTED && strcmp(seen.state_host, "192.168.1.77") == 0);

	CASE("an address as a person types it, as with a pairing code");
	CHECK(hello_accept(" http://192.168.1.10:3000/") == ESP_OK);
	CHECK(hello_accepted_get(url) && strcmp(url, OWN) == 0);

	CASE("the word counts for ten minutes, then it is gone for good");
	script_later(599);
	CHECK(hello_accepted_get(url));
	script_later(1);
	CHECK(!hello_accepted_get(url) && url[0] == '\0');
	script_later(-300);
	CHECK(!hello_accepted_get(url));

	CASE("not an address: refused, the word given before stays");
	CHECK(hello_accept(LAN) == ESP_OK);
	CHECK(hello_accept("") == ESP_ERR_INVALID_ARG);
	CHECK(hello_accept(NULL) == ESP_ERR_INVALID_ARG);
	CHECK(hello_accept("ftp://192.168.1.77") == ESP_ERR_INVALID_ARG);
	CHECK(hello_accepted_get(url) && strcmp(url, LAN) == 0);

	CASE("disconnected: neither an offer nor a word from before counts");
	hello_offer_set(LAN2);
	hello_offer_clear();
	CHECK(!hello_accepted_get(url) && !hello_offer(url, sizeof(url)));

	CASE("a gateway with a certificate, or that still belongs to a cloud, accepts no other");
	script_reset("");
	script_belongs(true, true);
	CHECK(hello_accept(LAN) == ESP_ERR_INVALID_STATE);
	script_belongs(false, true);
	CHECK(hello_accept(LAN) == ESP_ERR_INVALID_STATE);
	CHECK(!hello_accepted_get(url) && seen.kicked == 0);

	return t_result("t_offer");
}
