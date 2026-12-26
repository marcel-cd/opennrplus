// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Asking the cloud for a member's join record (rules K2, C1:
 * every member gets the network's keys and changes, whichever gateway
 * admitted it). A node that is online here was admitted by a join server
 * — this one, or another gateway's; without the record of its join this
 * one cannot send it anything. So when a joined node of the cloud's
 * roster sends a message and the registry does not have it, the gateway
 * asks the cloud for the record (JoinNode CHANGE_NEED, join_report.c);
 * the answer is a JoinCommand (join_cmd.c, join_import.c). It asks again
 * for a member whose record it has when updates stay unanswered although
 * the node is heard: the record may have moved on at another gateway. A
 * member that leaves its updates unanswered gets no further ones until
 * it is heard again, so that it does not keep the others waiting. When
 * and how often: join_ask.h. Questions only with a broker session.
 *
 * join_server_heard() runs on the SLIP receive task for every
 * application message: tables in RAM only, never the flash or the
 * network (the question is copied into the publish queue).
 */

#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#include "join_ask.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_report.h"
#include "join_server.h"
#include "modules/device_roster/device_roster.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "join_need";

_Static_assert(JOIN_ASK_NODES >= JOIN_REGISTRY_MAX, "every member can wait to be heard");

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static join_ask_t s_ask;
static bool s_full_said; /* "the registry is full", once until it has room again */
static atomic_bool s_up; /* the registry is there: the radio's frames come before */

static uint32_t now_s(void)
{
	return (uint32_t)(esp_timer_get_time() / 1000000);
}

struct roster_find {
	const uint8_t *eui64;
	uint32_t long_rd_id;
};

static bool roster_visit(const uint8_t eui64[8], uint8_t hw_model, uint32_t long_rd_id,
			 void *user)
{
	struct roster_find *f = user;

	(void)hw_model;
	if (memcmp(eui64, f->eui64, 8) != 0) {
		return true;
	}
	f->long_rd_id = long_rd_id;
	return false;
}

bool join_need_roster_id(const uint8_t eui64[8], uint32_t *long_rd_id)
{
	struct roster_find f = {.eui64 = eui64};

	device_roster_iter(roster_visit, &f);
	*long_rd_id = f.long_rd_id;
	return f.long_rd_id != 0U;
}

static void ask(const uint8_t eui64[8], uint32_t long_rd_id, const char *why)
{
	char e[17];

	join_eui64_str(eui64, e);
	ESP_LOGI(TAG, "%s (0x%04x): %s — the cloud is asked for its join record", e,
		 (unsigned int)long_rd_id, why);
	join_report_need(eui64, long_rd_id);
}

bool join_need_member_joins(const uint8_t eui64[8], uint32_t long_rd_id)
{
	bool may_ask = atomic_load(&s_up) && join_registry_count() < JOIN_REGISTRY_MAX &&
		       mqtt_is_connected();
	bool none = false, now = false;

	if (!may_ask) {
		return false;
	}
	taskENTER_CRITICAL(&s_mux);
	none = join_ask_said_none(&s_ask, eui64);
	if (!none) {
		now = join_ask_no_record(&s_ask, eui64, now_s(), true);
	}
	taskEXIT_CRITICAL(&s_mux);
	if (now) {
		ask(eui64, long_rd_id, "it joins here, no record of its join here");
	}
	return !none;
}

void join_need_start(void)
{
	atomic_store(&s_up, true);
}

void join_server_heard(const uint8_t eui64[8])
{
	uint32_t id = 0;

	if (!atomic_load(&s_up)) {
		return;
	}
	bool mine = join_registry_heard(eui64, now_s());
	/* Only a joined node of the cloud's roster: the cloud has no record
	 * of another one (a pledge, a node the radio cannot name). Not one
	 * removed here that the cloud still lists. */
	bool joined = join_need_roster_id(eui64, &id) && !join_removed_has(eui64);
	bool full = !mine && join_registry_count() >= JOIN_REGISTRY_MAX;
	bool may_ask = joined && !full && mqtt_is_connected();
	bool now = false, say_full = false, back = false;

	taskENTER_CRITICAL(&s_mux);
	now = join_ask_heard(&s_ask, eui64, now_s(), may_ask, &back) == JOIN_ASK_NOW;
	if (!now && !mine && joined && full) {
		say_full = !s_full_said; /* no room for it: nothing to ask for */
		s_full_said = true;
	} else if (!now && !mine && joined) {
		/* Not in the registry: no record of its join here. One in the
		 * registry has a record, or the update scan says it lacks one. */
		now = join_ask_no_record(&s_ask, eui64, now_s(), may_ask);
		s_full_said = false;
	}
	taskEXIT_CRITICAL(&s_mux);
	if (say_full) {
		ESP_LOGW(TAG, "the registry is full (%u nodes): no join record asked for further "
			 "members, they get no changes from this gateway",
			 (unsigned)JOIN_REGISTRY_MAX);
	}
	if (back) {
		char s[17];

		join_eui64_str(eui64, s);
		ESP_LOGI(TAG, "%s is heard again: it gets its updates again", s);
		join_update_request();
	}
	if (now) {
		ask(eui64, id, back   ? "heard, but it left its updates unanswered"
			       : mine ? "no record of its join here"
				      : "not in the registry");
	}
}

void join_need_lacks(const uint8_t eui64[8])
{
	taskENTER_CRITICAL(&s_mux);
	(void)join_ask_no_record(&s_ask, eui64, now_s(), false); /* asked when it is heard */
	taskEXIT_CRITICAL(&s_mux);
}

void join_need_unanswered(const uint8_t eui64[8], uint32_t long_rd_id)
{
	uint32_t listed = 0;
	bool may_ask = join_need_roster_id(eui64, &listed) && mqtt_is_connected();
	join_ask_unanswered_t r;
	char s[17];

	taskENTER_CRITICAL(&s_mux);
	r = join_ask_unanswered(&s_ask, eui64, now_s(), may_ask);
	taskEXIT_CRITICAL(&s_mux);
	if (r == JOIN_ASK_GAVE_UP || r == JOIN_ASK_GAVE_UP_ASK) {
		join_eui64_str(eui64, s);
		ESP_LOGW(TAG, "%s: %u updates unanswered — no further ones until it is heard "
			 "again", s, (unsigned)JOIN_ASK_UNANSWERED);
	}
	if (r == JOIN_ASK_GO_ON_ASK || r == JOIN_ASK_GAVE_UP_ASK) {
		ask(eui64, long_rd_id, "heard, but it left its updates unanswered");
	}
}

bool join_need_waits(const uint8_t eui64[8], uint8_t *tries)
{
	bool waits;

	taskENTER_CRITICAL(&s_mux);
	waits = join_ask_waits(&s_ask, eui64);
	*tries = join_ask_tries(&s_ask, eui64);
	taskEXIT_CRITICAL(&s_mux);
	return waits;
}

void join_need_none(const uint8_t eui64[8])
{
	bool first;
	char e[17];

	taskENTER_CRITICAL(&s_mux);
	first = join_ask_none(&s_ask, eui64, now_s());
	taskEXIT_CRITICAL(&s_mux);
	if (first) {
		join_eui64_str(eui64, e);
		ESP_LOGW(TAG, "%s: the cloud has no record of its join — it must join again "
			 "before it can get changes and new keys", e);
	}
}

void join_need_given(const uint8_t eui64[8])
{
	taskENTER_CRITICAL(&s_mux);
	join_ask_given(&s_ask, eui64);
	taskEXIT_CRITICAL(&s_mux);
}

void join_need_done(const uint8_t eui64[8])
{
	taskENTER_CRITICAL(&s_mux);
	join_ask_done(&s_ask, eui64);
	taskEXIT_CRITICAL(&s_mux);
}

void join_need_clear(void)
{
	taskENTER_CRITICAL(&s_mux);
	memset(&s_ask, 0, sizeof(s_ask));
	s_full_said = false;
	taskEXIT_CRITICAL(&s_mux);
}
