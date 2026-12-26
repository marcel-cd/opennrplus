// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/hello_where.c and hello_check.c in a build with a maker's cloud
 * (CONFIG_ONRP_CLOUD_URL, here "cloud.example": test/run.sh): it takes
 * the LAN's place in the order. The world: hello_script.c. */

#include <string.h>

#include "check.h"
#include "hello_script.h"

int main(void)
{
	hello_round_t r;

	CASE("nothing on file: the built-in cloud is asked, the LAN is not");
	script_reset("");
	script_cloud(FAR, HELLO_ANSWER_PENDING);
	script_lan(LAN, LAN);
	hello_round(NULL, true, &r);
	CHECK(r.at == HELLO_AT_BUILT_IN && r.answer == HELLO_ANSWER_PENDING);
	CHECK(seen.n_asked == 1 && script_asked(0, FAR) && seen.looks == 0);

	CASE("a gateway with nodes: the maker chose the built-in cloud, it adds it as before");
	script_reset("");
	script_cloud(FAR, HELLO_ANSWER_OFFER);
	hello_round(NULL, true, &r);
	CHECK(r.answer == HELLO_ANSWER_ADDED && seen.chosen && strcmp(seen.own, FAR) == 0);

	CASE("a check, its cloud is the built-in one and gives no answer: asked once, not twice");
	script_reset(FAR);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.unlisted == 0 && seen.enrolled == 0);

	CASE("a check, its cloud is the built-in one and says pending: no longer listed");
	script_reset(FAR);
	script_cloud(FAR, HELLO_ANSWER_PENDING);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 1 && seen.unlisted == 1);

	CASE("a check, its cloud is another and silent, the built-in says refused: nothing changes");
	script_reset(OWN);
	script_cloud(FAR, HELLO_ANSWER_REFUSED);
	hello_check_run(NULL);
	CHECK(seen.n_asked == 2 && script_asked(0, OWN) && script_asked(1, FAR));
	CHECK(seen.unlisted == 0 && strcmp(seen.own, OWN) == 0);

	return t_result("t_builtin");
}
