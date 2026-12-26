// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/hello_where.c: one round of a gateway without a certificate —
 * where its hello goes, in which order, and which address is kept. The
 * world: hello_script.c. */

#include <string.h>

#include "check.h"
#include "hello.h"
#include "hello_script.h"

static hello_round_t r;

static void looking_in_the_lan(void)
{
	CASE("nothing on file, no cloud in the LAN: nobody is asked");
	script_reset("");
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_NONE && r.answer == HELLO_ANSWER_NONE && seen.n_asked == 0);

	CASE("nothing on file, a cloud in the LAN answers pending: no address kept yet");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_LAN && r.answer == HELLO_ANSWER_PENDING);
	CHECK(strcmp(r.host, "192.168.1.77") == 0 && strcmp(r.url, LAN) == 0);
	CHECK(seen.own[0] == '\0' && seen.looks == 1);

	CASE("the LAN's cloud is asked again without a new look, and kept once it adds the gateway");
	script_cloud(LAN, HELLO_ANSWER_ADDED);
	hello_round(NULL, true, &r);
	CHECK(seen.looks == 1 && seen.n_asked == 2 && r.answer == HELLO_ANSWER_ADDED);
	CHECK(strcmp(seen.own, LAN) == 0);

	CASE("the LAN's cloud gives no answer: a new look each round, at its next address");
	script_reset("");
	script_lan(LAN, LAN2);
	hello_round(NULL, true, &r);
	hello_round(NULL, true, &r);
	hello_round(NULL, true, &r);
	CHECK(seen.n_asked == 3 && seen.looks == 3);
	CHECK(r.at == HELLO_AT_LAN && r.answer == HELLO_ANSWER_NONE);
	CHECK(strcmp(seen.asked[0], seen.asked[1]) != 0 && strcmp(seen.asked[0], seen.asked[2]) == 0);
}

/* It was added before: its cloud's address is on file. */
static void belonging_to_a_cloud(void)
{
	CASE("its cloud says pending at its address: asked there, the LAN is not");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_OWN && r.answer == HELLO_ANSWER_PENDING);
	CHECK(seen.n_asked == 1 && seen.looks == 0);

	CASE("its cloud adds it again: the answer of its own address");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_ADDED);
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_OWN && r.answer == HELLO_ANSWER_ADDED && strcmp(seen.own, OWN) == 0);

	CASE("no answer at its address: the LAN's cloud is asked in the same round");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_round(NULL, true, &r);
	CHECK(seen.n_asked == 2 && script_asked(0, OWN) && script_asked(1, LAN));
	CHECK(r.at == HELLO_AT_LAN && r.answer == HELLO_ANSWER_PENDING && strcmp(seen.own, OWN) == 0);

	CASE("no answer at its address, no cloud in the LAN: its own cloud's silence is the result");
	script_reset(OWN);
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_OWN && r.answer == HELLO_ANSWER_NONE);
	CHECK(strcmp(r.host, "192.168.1.10") == 0);
}

/* The gateway runs a network with nodes and belongs to no cloud: one
 * found in the LAN would add it (HELLO_ANSWER_OFFER, hello_script.h). */
static void with_nodes(void)
{
	char url[CLOUD_URL_MAX];

	CASE("a cloud in the LAN wants to add it: an offer, its address is not kept");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_OFFER);
	script_lan(LAN, LAN);
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_LAN && r.answer == HELLO_ANSWER_OFFER && !seen.chosen);
	CHECK(hello_offer(url, sizeof(url)) && strcmp(url, LAN) == 0 && seen.own[0] == '\0');

	CASE("... again and again: it stays an offer");
	hello_round(NULL, true, &r);
	CHECK(r.answer == HELLO_ANSWER_OFFER && seen.own[0] == '\0');

	CASE("... accepted: that cloud is asked first and alone, adds it, the word is used up");
	CHECK(hello_accept(LAN) == ESP_OK && seen.kicked == 1 && seen.state == HELLO_ACCEPTED);
	seen.n_asked = 0;
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_ACCEPTED && r.answer == HELLO_ANSWER_ADDED && seen.chosen);
	CHECK(seen.n_asked == 1 && script_asked(0, LAN) && strcmp(seen.own, LAN) == 0);
	CHECK(!seen.own_given && !hello_accepted_get(url) && !hello_offer(url, sizeof(url)));

	CASE("another cloud is in the LAN by now: the word for the first does not count for it");
	script_reset("");
	script_cloud(LAN2, HELLO_ANSWER_OFFER);
	script_lan(LAN2, LAN2);
	CHECK(hello_accept(LAN) == ESP_OK);
	hello_round(NULL, true, &r);
	CHECK(script_asked(0, LAN) && script_asked(1, LAN2) && !seen.chosen);
	CHECK(r.answer == HELLO_ANSWER_OFFER && seen.own[0] == '\0');

	CASE("the cloud with the offer says pending now: no offer any more");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_OFFER);
	script_lan(LAN, LAN);
	hello_round(NULL, true, &r);
	script_cloud(LAN, HELLO_ANSWER_PENDING);
	hello_round(NULL, true, &r);
	CHECK(!hello_offer(url, sizeof(url)));

	CASE("a pairing code with a mistyped address waits, then the LAN's cloud is accepted: asked");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_OFFER);
	script_lan(LAN, LAN);
	script_pair("http://192.168.1.99:3000/api", "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(seen.n_asked == 1 && !script_asked(0, LAN));
	CHECK(hello_accept(LAN) == ESP_OK);
	hello_round(NULL, true, &r);
	CHECK(seen.n_asked == 2 && script_asked(1, LAN) && r.answer == HELLO_ANSWER_ADDED);

	CASE("a pairing code is a person's word too: added without an offer");
	script_reset("");
	script_cloud(FAR, HELLO_ANSWER_OFFER);
	script_pair(FAR, "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(seen.chosen && r.answer == HELLO_ANSWER_ADDED && strcmp(seen.own, FAR) == 0);
}

static void with_a_pairing_code(void)
{
	char url[CLOUD_URL_MAX];

	CASE("a pairing code: asked there alone and with the code; refused, it is dropped");
	script_reset(OWN);
	script_cloud(FAR, HELLO_ANSWER_REFUSED);
	script_cloud(OWN, HELLO_ANSWER_PENDING);
	script_pair(FAR, "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(seen.n_asked == 1 && script_asked(0, FAR) && strcmp(seen.code, "K7QPM2XD") == 0);
	CHECK(r.at == HELLO_AT_PAIR && seen.pair_dropped == 1 && seen.state == HELLO_PAIRING);
	CHECK(strcmp(seen.state_host, "cloud.example") == 0);

	CASE("a pairing code, no answer: kept for the next round");
	script_reset("");
	script_pair(FAR, "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(seen.n_asked == 1 && seen.pair_dropped == 0 && r.answer == HELLO_ANSWER_NONE);

	CASE("a pairing code taken: dropped, its address kept as the cloud's");
	script_reset("");
	script_cloud(FAR, HELLO_ANSWER_ADDED);
	script_pair(FAR, "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(seen.pair_dropped == 1 && strcmp(seen.own, FAR) == 0);

	CASE("a pairing code, a new board took its place: kept for the hello with its own network");
	script_reset("");
	script_cloud(FAR, HELLO_ANSWER_REPLACED);
	script_pair(FAR, "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(r.answer == HELLO_ANSWER_REPLACED && seen.pair_dropped == 0);

	CASE("the address given with a code is marked so: the LAN cannot replace it later");
	script_reset("");
	script_cloud(FAR, HELLO_ANSWER_ADDED);
	script_pair(FAR, "K7QPM2XD");
	hello_round(NULL, true, &r);
	CHECK(seen.own_given && seen.chosen);

	CASE("the cloud last said hello to is the one the shell shows");
	hello_cloud_url(url, sizeof(url));
	CHECK(strcmp(url, FAR) == 0);
}

int main(void)
{
	looking_in_the_lan();
	belonging_to_a_cloud();
	with_nodes();
	with_a_pairing_code();
	return t_result("t_round");
}
