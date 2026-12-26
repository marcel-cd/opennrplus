// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/hello_check.c (with hello_where.c): what a check of an added
 * gateway makes of the answers — who is asked, what is kept, when the
 * gateway takes itself for no longer listed. The world: hello_script.c. */

#include <string.h>

#include "check.h"
#include "hello_script.h"

static bool nothing_changed(const char *own)
{
	return seen.unlisted == 0 && seen.replaced == 0 && seen.enrolled == 0 &&
	       strcmp(seen.own, own) == 0;
}

static void at_its_own_address(void)
{
	CASE("its cloud answers with the certificate it has: nothing to do");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_SAME);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && script_asked(0, OWN) && seen.looks == 0);
	CHECK(nothing_changed(OWN) && seen.state == HELLO_ADDED);

	CASE("its cloud answers with a new certificate: MQTT is told");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_ADDED);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.enrolled == 1 && seen.unlisted == 0);
	CHECK(seen.state == HELLO_ADDED);

	CASE("its cloud answers pending: no longer listed, the address stays");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.unlisted == 1 && seen.enrolled == 0);
	CHECK(strcmp(seen.unlisted_host, "192.168.1.10") == 0 && strcmp(seen.own, OWN) == 0);

	CASE("its cloud says a new board took its place, its proof verified: the network goes");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_REPLACED);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.replaced == 1 && seen.unlisted == 0);
	CHECK(strcmp(seen.replaced_host, "192.168.1.10") == 0 && strcmp(seen.own, OWN) == 0);

	CASE("its cloud answers refused: no longer listed");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_REFUSED);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.unlisted == 1);

	CASE("the network is down: nobody is asked");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_PENDING);
	script_net(false);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 0 && nothing_changed(OWN));

	CASE("a pairing code waits: a check does not use it");
	script_reset(OWN);
	script_cloud(OWN, HELLO_ANSWER_SAME);
	script_pair(FAR, "K7QPM2XD");
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && script_asked(0, OWN) && seen.code[0] == '\0');
	CHECK(seen.pair_dropped == 0);
}

static void no_answer_at_its_address(void)
{
	CASE("the cloud in the LAN has its certificate: that is its cloud, the address moves");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_SAME);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 2 && script_asked(0, OWN) && script_asked(1, LAN));
	CHECK(seen.unlisted == 0 && seen.enrolled == 0 && strcmp(seen.own, LAN) == 0);

	CASE("the cloud in the LAN has a new certificate for it: taken, the address moves");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_ADDED);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.enrolled == 1 && seen.unlisted == 0 && strcmp(seen.own, LAN) == 0);

	CASE("a cloud in the LAN says pending: not its cloud's word, nothing changes");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 2 && nothing_changed(OWN));

	CASE("a cloud in the LAN says refused: nothing changes");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_REFUSED);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 2 && nothing_changed(OWN));

	CASE("a cloud in the LAN added it with a certificate the pin does not allow: nothing taken");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_NOT_OURS);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(nothing_changed(OWN));
	CHECK(seen.state == HELLO_NOT_OURS && strcmp(seen.state_host, "192.168.1.77") == 0);

	CASE("a cloud in the LAN says a new board took its place, its proof verified: believed");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_REPLACED);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.replaced == 1 && strcmp(seen.replaced_host, "192.168.1.77") == 0);
	CHECK(seen.unlisted == 0 && seen.enrolled == 0 && strcmp(seen.own, OWN) == 0);

	CASE("the cloud was found in the LAN and has another address there now: looked for again");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_SAME);
	script_lan(LAN, LAN);
	hello_check_run(NULL); /* found and kept */
	CHECK(strcmp(seen.own, LAN) == 0 && seen.looks == 1);
	script_cloud(LAN, HELLO_ANSWER_NONE);
	script_cloud(LAN2, HELLO_ANSWER_ADDED); /* the broker moved with it */
	script_lan(LAN2, LAN2);
	hello_check_run(NULL);
	CHECK(seen.looks == 2 && script_asked(1, LAN) && script_asked(2, LAN2));
	CHECK(strcmp(seen.own, LAN2) == 0 && seen.enrolled == 1);

	CASE("... and gone from there for a while, then back at the old one: followed as well");
	script_cloud(LAN2, HELLO_ANSWER_NONE);
	script_lan(NULL, NULL);
	seen.n_asked = 0;
	hello_check_run(NULL);
	CHECK(strcmp(seen.own, LAN2) == 0);
	script_cloud(LAN, HELLO_ANSWER_SAME);
	script_lan(LAN, LAN);
	seen.n_asked = 0;
	hello_check_run(NULL);
	CHECK(strcmp(seen.own, LAN) == 0);

	CASE("an address a person gave is not replaced by one in the LAN with the same certificate");
	script_reset(OWN);
	script_own_given();
	script_cloud(LAN, HELLO_ANSWER_ADDED); /* a certificate is no secret */
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(strcmp(seen.own, OWN) == 0 && seen.own_given && seen.unlisted == 0);
	seen.n_asked = 0;
	script_cloud(OWN, HELLO_ANSWER_ADDED); /* its cloud is back */
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && script_asked(0, OWN) && seen.enrolled == 2);

	CASE("nor is an https one");
	script_reset(FAR);
	script_cloud(LAN, HELLO_ANSWER_SAME);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(strcmp(seen.own, FAR) == 0);

	CASE("a cloud in the LAN would add it, but nobody chose it: an offer, nothing taken");
	script_reset(OWN);
	script_cloud(LAN, HELLO_ANSWER_OFFER);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(nothing_changed(OWN) && seen.state == HELLO_OFFER && !seen.chosen);

	CASE("no cloud in the LAN either: nothing changes");
	script_reset(OWN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.looks == 1 && nothing_changed(OWN));
}

/* A gateway added by a firmware that did not keep the address. */
static void no_address_on_file(void)
{
	CASE("no address on file, the LAN's cloud has its certificate: its address is kept");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_SAME);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.unlisted == 0 && strcmp(seen.own, LAN) == 0);

	CASE("no address on file, the LAN's cloud says pending: its cloud, no longer listed");
	script_reset("");
	script_cloud(LAN, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.unlisted == 1 && strcmp(seen.own, LAN) == 0);

	CASE("no address on file, no cloud anywhere: nothing changes");
	script_reset("");
	hello_check_run(NULL);
	CHECK(seen.n_asked == 0 && nothing_changed(""));
}

int main(void)
{
	at_its_own_address();
	no_answer_at_its_address();
	no_address_on_file();
	return t_result("t_check");
}
