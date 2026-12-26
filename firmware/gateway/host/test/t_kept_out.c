// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A node removed at the gateway stays out, with the firmware's files as
 * they run there: the cloud away while its roster still names the node a
 * member, a decision of the operator from before, a join record that
 * comes late, the power gone before any write — and who may let it in
 * again. The world: keys_world.h; the list itself: t_removed.c. */

#include "check.h"
#include "keys_world.h"

#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_removed_list.h"
#include "modules/join_server/join_server.h"
#include "modules/net_config/net_config.h"

#define DAY 86400

static bool run(void (*scene)(void))
{
	return w_run(scene, &t_failed);
}

static bool member(int n)
{
	join_registry_entry_t e;

	return join_registry_find(W->node[n].eui64, &e);
}

static bool kept_out(int n)
{
	return join_removed_has(W->node[n].eui64);
}

static void all_join(void)
{
	for (int n = 0; n < W_NODES; n++) {
		W->window = true;
		CHECK(w_join(n) == ONRP_COJP_OK);
	}
	w_secs(60);
	CHECK(!W->enrolled || W->n_listed == W_NODES);
}

/* It asks and is refused, for this reason. */
static void check_refused(int n, int why)
{
	int before = W->refused;

	CHECK(w_join(n) == ONRP_COJP_UNKNOWN);
	CHECK(W->refused == before + 1 && W->why == why && !member(n));
}

/* ---- The cloud away ---------------------------------------------------- */

static void removed_offline(void)
{
	all_join();
	w_session(false);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	CHECK(!member(1) && kept_out(1) && device_roster_joined(W->node[1].eui64));
	check_refused(1, JOIN_WHY_REMOVED);
	w_secs(DAY);
	check_refused(1, JOIN_WHY_REMOVED);
}

static void still_out(void)
{
	int asked = W->asked;

	CHECK(kept_out(1)); /* over the restart */
	check_refused(1, JOIN_WHY_REMOVED);
	/* The cloud is back and slow: its roster names the node a member. */
	W->cloud_slow = true;
	w_session(true);
	w_secs(5);
	CHECK(W->told_removed == 1);
	check_refused(1, JOIN_WHY_REMOVED);
	join_server_heard(W->node[1].eui64); /* it still has the keys and sends */
	CHECK(W->asked == asked);
	w_record(1, 0);
	CHECK(!member(1) && kept_out(1));
	w_secs(400);
	CHECK(W->told_removed == 2 && kept_out(1)); /* once more, it did not answer */
	/* The connection breaks before the cloud took it. */
	w_session(false);
	w_secs(100);
	W->cloud_slow = false;
	w_session(true);
	w_secs(10);
	CHECK(W->told_removed == 3 && !kept_out(1));
	CHECK(!device_roster_joined(W->node[1].eui64));
	check_refused(1, JOIN_WHY_CLOSED); /* a stranger like any other */
	w_secs(1000);
	CHECK(W->told_removed == 3 && !w_in(1) && w_in(0) && W->lies == 0);
}

/* The operator approves it once the cloud took its removal. */
static void approved_after(void)
{
	w_list(1, DEVICE_ROSTER_APPROVED);
	w_secs(1000);
	CHECK(W->told_removed == 3); /* the approval is not taken back */
	CHECK(w_join(1) == ONRP_COJP_OK && member(1) && w_in(1));
	w_secs(100);
	CHECK(member(1) && device_roster_joined(W->node[1].eui64));
}

/* What the operator decided before the removal does not let it in. */
static void approved_before(void)
{
	all_join();
	w_session(false);
	for (int state = DEVICE_ROSTER_KNOWN; state <= DEVICE_ROSTER_APPROVED; state++) {
		w_list(state, state);
		CHECK(join_server_remove(W->node[state].eui64) == ESP_OK);
		check_refused(state, JOIN_WHY_REMOVED);
	}
	w_session(true);
	w_secs(10);
	CHECK(!kept_out(1) && !kept_out(2) && W->n_listed == 2);
	check_refused(1, JOIN_WHY_CLOSED);
	check_refused(2, JOIN_WHY_CLOSED);
}

/* Admitted and removed while the cloud was away: it never knew it. */
static void never_listed(void)
{
	w_session(false);
	W->window = true;
	CHECK(w_join(1) == ONRP_COJP_OK);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_session(true);
	w_secs(5);
	CHECK(W->told_removed == 1 && kept_out(1));
	w_secs(60);
	CHECK(W->told_removed == 1 && !kept_out(1));
}

/* ---- A person's decision, no cloud, another cloud ---------------------- */

static void a_person_lets_in(void)
{
	uint32_t before;

	all_join();
	before = W->node[1].id;
	w_session(false);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	W->window = true; /* the button, the shell */
	CHECK(w_join(1) == ONRP_COJP_OK);
	CHECK(member(1) && !kept_out(1) && W->node[1].id != before);
	w_session(true);
	w_secs(1500);
	CHECK(W->told_removed == 0 && member(1)); /* the cloud does not hear of it */
	CHECK(w_in(1) && W->lost == 0 && W->lies == 0);
}

static void without_cloud(void)
{
	all_join();
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	CHECK(kept_out(1)); /* for the cloud it is added to one day */
	check_refused(1, JOIN_WHY_REMOVED);
	w_secs(1500);
	CHECK(!w_in(1) && w_in(0));
	W->window = true;
	CHECK(w_join(1) == ONRP_COJP_OK && w_in(1) && !kept_out(1));
}

/* No cloud, so nobody takes one off the list: that keeps no node in. */
static void without_cloud_full(void)
{
	uint8_t e[8] = {0xEE};

	all_join();
	for (unsigned int i = 0; i < 2U * JOIN_REMOVED_MAX; i++) {
		e[7] = (uint8_t)i;
		CHECK(join_removed_add(e, 0x0700 + i) == ESP_OK && join_removed_has(e));
	}
	W->fail = W->writes + 1;
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	CHECK(!member(1) && kept_out(1));
}

static void leaves_its_cloud(void)
{
	all_join();
	w_session(false);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	CHECK(kept_out(1));
	w_disconnect();
	CHECK(kept_out(1) && !member(1) && member(0));
	check_refused(1, JOIN_WHY_REMOVED);
	w_secs(1500);
	CHECK(!w_in(1) && w_in(0)); /* and the keys changed */
}

/* Weeks later: the same cloud again, its roster has the node as joined. */
static void the_same_cloud(void)
{
	for (int n = 0; n < W_NODES; n++) {
		w_list(n, DEVICE_ROSTER_JOINED);
	}
	CHECK(kept_out(1) && device_roster_joined(W->node[1].eui64));
	w_session(true);
	check_refused(1, JOIN_WHY_REMOVED);
	w_secs(400);
	CHECK(W->told_removed == 1 && !kept_out(1) && !device_roster_joined(W->node[1].eui64));
	check_refused(1, JOIN_WHY_CLOSED);
}

/* A follower: the owner learns of it by the report, whenever it comes. */
static void at_a_follower(void)
{
	all_join();
	w_session(false);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	check_refused(1, JOIN_WHY_REMOVED);
	w_session(true);
	w_secs(10);
	CHECK(W->told_removed == 1 && !kept_out(1));
}

/* ---- The list full, the flash, the power ------------------------------- */

static void list_full(void)
{
	uint8_t e[8] = {0xEE};
	unsigned int in = 0;

	all_join();
	w_session(false);
	while (in <= JOIN_REMOVED_MAX) {
		e[7] = (uint8_t)in;
		if (join_removed_add(e, 0x0700 + in) != ESP_OK) {
			break;
		}
		in++;
	}
	CHECK(in == JOIN_REMOVED_MAX);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_ERR_NO_MEM);
	CHECK(member(1) && !kept_out(1)); /* not removed, and that is said */
	w_session(true);
	w_secs(100); /* the cloud has them: there is room again */
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK && !member(1));
}

static void removal(void)
{
	(void)join_server_remove(W->node[1].eui64);
	w_secs(10);
}

/* Out for good, or a member as before: never "removed" and let in. */
static void after(void)
{
	bool in = member(1);

	CHECK(!(in && kept_out(1)));
	if (in) {
		CHECK(w_join(1) == ONRP_COJP_OK);
		return;
	}
	check_refused(1, JOIN_WHY_REMOVED);
	w_session(true);
	w_secs(1500);
	CHECK(!device_roster_joined(W->node[1].eui64) && !kept_out(1) && !member(1));
	check_refused(1, JOIN_WHY_CLOSED);
	CHECK(!w_in(1) && w_in(0) && w_in(2) && w_in(3)); /* the keys changed too */
}

static void joined_offline(void)
{
	all_join();
	w_session(false);
}

static void test_flash(void)
{
	static world_t joined;
	int cuts = 0;

	(void)run(joined_offline);
	joined = *W;
	CASE("the power gone before any write of a removal: out for good, or not removed");
	for (int i = 1; i < 100; i++) {
		*W = joined;
		W->cut = W->writes + i;
		if (!run(removal)) {
			break;
		}
		cuts++;
		(void)run(after);
	}
	CHECK(cuts >= 4);

	CASE("a write that fails, any of them: the same");
	for (int i = 1; i <= cuts; i++) {
		*W = joined;
		W->fail = W->writes + i;
		(void)run(removal);
		(void)run(after);
	}
}

static void with_cloud(void)
{
	w_new();
	W->enrolled = true;
	W->session = true;
}

int main(void)
{
	CASE("removed while the cloud is away: refused, over a restart, until the cloud took it");
	with_cloud();
	(void)run(removed_offline);
	(void)run(still_out);

	CASE("the operator approves it after that: it is let in");
	(void)run(approved_after);

	CASE("known or approved from before the removal: refused all the same");
	with_cloud();
	(void)run(approved_before);

	CASE("one the cloud never had: told once, then forgotten");
	with_cloud();
	(void)run(never_listed);

	CASE("a person opens joining at the gateway and it joins: a member like before");
	with_cloud();
	(void)run(a_person_lets_in);

	CASE("a gateway without a cloud: removed is removed, a person lets it in again");
	w_new();
	(void)run(without_cloud);

	CASE("... however many, and also if the flash takes no write");
	w_new();
	(void)run(without_cloud_full);

	CASE("the gateway lets go of its cloud and comes back to it later: still removed");
	with_cloud();
	(void)run(leaves_its_cloud);
	W->enrolled = true;
	(void)run(the_same_cloud);

	CASE("a gateway that follows another one");
	with_cloud();
	W->follower = true;
	(void)run(at_a_follower);

	CASE("the list is full: the node is not removed, and none is forgotten");
	with_cloud();
	(void)run(list_full);

	with_cloud();
	test_flash();

	return t_result("t_kept_out");
}
