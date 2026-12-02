// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * One join (join thread only; see join_client.h): the MAC as a pledge,
 * the pledge's protocol over the join link, and what ends the join.
 *
 *  - A member searches only its own network (its Network ID, its key
 *    pinned). Otherwise the pledge searches every network that announces
 *    joining, the strongest first (plan 5.2c, J1, TS 103 636-4 5.1.4).
 *  - A network that refuses it or does not answer is excluded for this
 *    join and the search goes on (5.1.4), up to
 *    ONRP_MAC_PLEDGE_EXCLUDE_MAX networks.
 *  - No association within join.search_s of the start: the join ends
 *    (a battery node does not search for ever).
 * What a successful join leaves behind: join_member.c.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/mac/core.h>

#include "events.h"
#include "identity.h"
#include "join_client.h"
#include "join_priv.h"
#include "node_data.h"
#include "node_mac.h"

LOG_MODULE_DECLARE(join, CONFIG_APP_LOG_LEVEL);

static struct onrp_pledge pledge;
static struct onrp_pledge_cfg pcfg;
static uint8_t sk[IDENTITY_KEY_LEN], cred[IDENTITY_CRED_MAX], eui[IDENTITY_EUI64_LEN];
static struct join_membership pin;
static bool member;  /* pin is valid: only that network */
static bool running; /* a join runs: the MAC is a pledge */
static bool started; /* the pledge sent message_1 */
static bool unsent;  /* the last message did not reach the MAC */
static struct onrp_mac_pledge_search search;
static uint32_t search_until; /* ms: associated by then, or the join ends */
static uint8_t out[ONRP_COJP_MSG_MAX];

static uint32_t now_ms(void)
{
	return (uint32_t)k_uptime_get();
}

bool join_run_running(void)
{
	return running;
}

static void send(size_t len)
{
	if (len == 0U) {
		return;
	}
	int h = node_data_send(ONRP_CVG_EP_COJP, out, len); /* a handle, or -errno */

	unsent = h < 0;
	if (unsent) {
		LOG_WRN("%s → %u octets not sent (%d)", onrp_pledge_state_str(onrp_pledge_state(&pledge)),
			(unsigned int)len, h);
	} else {
		LOG_INF("%s → %u octets", onrp_pledge_state_str(onrp_pledge_state(&pledge)),
			(unsigned int)len);
	}
}

/* The pledge's configuration: identity, pinned key, join.* (C2). */
static int load(void)
{
	const struct onrp_mac_cfg *c = node_mac_cfg();
	int n = identity_cred(cred, sizeof(cred));

	member = join_member_get(&pin);
	if (n < 0 || identity_private(sk) != 0 || !identity_rec_eui64(eui)) {
		return -ENOENT;
	}
	pcfg = (struct onrp_pledge_cfg){.sk = sk,
					.cred = cred,
					.cred_len = (size_t)n,
					.kid = eui,
					.kid_len = sizeof(eui),
					.pin_x = member ? pin.x : NULL,
					.pin_y = member ? pin.y : NULL,
					.hw_model = identity_hw_model(),
					.reply_ms = (uint32_t)c->join.reply_s * 1000U,
					.attempts = c->join.attempts};
	return 0;
}

/* The MAC as a pledge again, with the networks it may take. */
static int pledge_start(void)
{
	int err;

	(void)node_mac_stop();
	err = node_mac_long_id_set(0); /* the temporary one */
	if (err == 0 && member) {
		err = node_mac_network_id_set(pin.network_id);
	}
	if (err == 0) {
		err = node_mac_start_pledge(&search);
	}
	running = err == 0;
	started = false;
	unsent = false;
	return err;
}

void join_run_start(void)
{
	int err = load();

	search = (struct onrp_mac_pledge_search){.any = !member};
	search_until = now_ms() + (uint32_t)node_mac_cfg()->join.search_s * 1000U;
	if (err == 0) {
		err = pledge_start();
	}
	if (err) {
		LOG_ERR("join not started (%d)", err);
		memset(sk, 0, sizeof(sk));
		return;
	}
	if (member) {
		LOG_INF("join: a pledge now, only network 0x%08x (its key pinned)", pin.network_id);
	} else {
		LOG_INF("join: a pledge now, every network that announces joining, for %u s",
			node_mac_cfg()->join.search_s);
	}
	tyBusPublish(APP_EVENT_JOIN_STARTED, NULL, 0);
}

/* The join ended: the pledge and the key wiped, the MAC as before. */
static void end(void)
{
	running = false;
	started = false;
	onrp_pledge_wipe(&pledge);
	memset(sk, 0, sizeof(sk));
	(void)node_mac_stop();
	join_member_resume();
	tyBusPublish(APP_EVENT_JOIN_ENDED, NULL, 0);
}

void join_run_stop(void)
{
	if (running) {
		LOG_INF("join stopped");
		end();
	}
}

/* Refused or failed there: another network, if one may still come. */
static bool search_on(void)
{
	uint32_t nid = node_mac_network_id();
	int32_t left = (int32_t)(search_until - now_ms());

	if (member || search.n_exclude >= ONRP_MAC_PLEDGE_EXCLUDE_MAX || left <= 0) {
		return false;
	}
	search.exclude[search.n_exclude++] = nid;
	onrp_pledge_wipe(&pledge);
	LOG_INF("network 0x%08x excluded, searching on for %d s", nid, left / 1000);
	return pledge_start() == 0;
}

void join_run_on_assoc_up(void)
{
	if (running && (!started || unsent)) {
		size_t n = 0;

		/* a new run when the last message never left */
		started = onrp_pledge_start(&pledge, &pcfg, now_ms(), out, sizeof(out), &n) == 0;
		send(n);
	}
}

void join_run_on_cojp(const uint8_t *data, size_t len)
{
	if (running && started) {
		size_t n = 0;
		int64_t t0 = k_uptime_get();

		(void)onrp_pledge_rx(&pledge, data, len, now_ms(), out, sizeof(out), &n);
		LOG_INF("← %u octets, %u ms", (unsigned int)len, (unsigned int)(k_uptime_get() - t0));
		send(n);
	}
}

int32_t join_run_wait_ms(void)
{
	if (!running) {
		return -1;
	}
	int32_t d = (int32_t)((started ? onrp_pledge_due(&pledge) : search_until) - now_ms());

	return d > 0 ? d : 0;
}

void join_run_timer(void)
{
	size_t n = 0;

	if (!running) {
		return;
	}
	if (!started) {
		if ((int32_t)(search_until - now_ms()) <= 0) {
			LOG_WRN("join: no network that announces joining took it in %u s",
				node_mac_cfg()->join.search_s);
			end();
		}
		return;
	}
	(void)onrp_pledge_tick(&pledge, now_ms(), out, sizeof(out), &n);
	send(n);
}

/* After a message or a timer: did the join end? */
void join_run_check(void)
{
	if (!running || !started) {
		return;
	}
	switch (onrp_pledge_state(&pledge)) {
	case ONRP_PLEDGE_JOINED:
		join_member_take(&pledge);
		running = false;
		started = false;
		onrp_pledge_wipe(&pledge);
		memset(sk, 0, sizeof(sk));
		tyBusPublish(APP_EVENT_JOINED, NULL, 0);
		break;
	case ONRP_PLEDGE_REFUSED:
		LOG_WRN("refused: %s (%s)",
			onrp_cojp_status_str(onrp_pledge_response(&pledge)->status),
			onrp_pledge_response(&pledge)->reason);
		if (!search_on()) {
			end();
		}
		break;
	case ONRP_PLEDGE_FAILED:
		LOG_WRN("join failed: %s (%d)",
			onrp_pledge_error(&pledge) == -EACCES ? "another network's join key"
			: onrp_pledge_error(&pledge) == -ETIMEDOUT ? "no answer"
								   : "error",
			onrp_pledge_error(&pledge));
		if (!search_on()) {
			end();
		}
		break;
	default:
		break;
	}
}

void join_run_info(struct join_client_info *info)
{
	int32_t left = (int32_t)(search_until - now_ms());

	info->running = running;
	info->searching = running && !started;
	info->search_left_s = info->searching && left > 0 ? (uint32_t)left / 1000U : 0U;
	info->excluded = search.n_exclude;
	info->state = onrp_pledge_state(&pledge);
	info->err = onrp_pledge_error(&pledge);
}
