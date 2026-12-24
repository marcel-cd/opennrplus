// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One join (the join thread only; <onrp/node_join.h>): the node as a
 * pledge, the pledge's protocol over the join link, and what ends it.
 *
 *  - A member searches only its own network (its Network ID, its key
 *    pinned), any parent of it: also one that does not announce joining
 *    (its way back in, K2, node_join_back.c). Otherwise the pledge searches every network that announces
 *    joining, the strongest first (J1, TS 103 636-4 5.1.4).
 *  - A network that refuses it or does not answer is excluded for this
 *    join and the search goes on (5.1.4), up to
 *    ONRP_MAC_PLEDGE_EXCLUDE_MAX networks.
 *  - No association within join.search_s of the start: the join ends
 *    (a node on a battery does not search for ever).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/cvg/ep.h>
#include <onrp/node_id.h>
#include <onrp/node_adv.h>

#include "../node_zephyr_priv.h"
#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define CRED_MAX 128U

static struct onrp_node *node;
static struct onrp_pledge pledge;
static struct onrp_pledge_cfg pcfg;
static uint8_t sk[ONRP_NODE_PUBLIC_KEY_LEN], cred[CRED_MAX], eui[ONRP_NODE_EUI64_LEN];
static struct join_membership pin;
static bool member;  /* pin is valid: only that network */
static bool running; /* a join runs: the node is a pledge */
static bool started; /* the pledge sent message_1 */
static bool unsent;  /* the last message did not reach the MAC */
static bool refused; /* the last join ended with the join server's refusal */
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

bool join_run_refused(void)
{
	return refused;
}

static void send(size_t len)
{
	int h;

	if (len == 0U) {
		return;
	}
	h = onrp_node_send(node, ONRP_NODE_BACKEND, ONRP_CVG_EP_COJP, ONRP_NODE_QOS_0, out, len);
	unsent = h < 0;
	if (unsent) {
		LOG_WRN("join: %s → %u octets not sent (%d)",
			onrp_pledge_state_str(onrp_pledge_state(&pledge)), (unsigned int)len, h);
	} else {
		LOG_INF("join: %s → %u octets", onrp_pledge_state_str(onrp_pledge_state(&pledge)),
			(unsigned int)len);
	}
}

/* The pledge's configuration: identity, pinned key, join.* (C2). */
static int load(void)
{
	const struct onrp_mac_cfg *c = &node->settings;
	int n = node_id_cred(cred, sizeof(cred));

	member = join_store_get(&pin);
	if (n < 0 || node_id_private(sk) != 0 || !node_id_rec_eui64(eui)) {
		return -ENOENT;
	}
	pcfg = (struct onrp_pledge_cfg){.sk = sk,
					.cred = cred,
					.cred_len = (size_t)n,
					.kid = eui,
					.kid_len = sizeof(eui),
					.pin_x = member ? pin.x : NULL,
					.pin_y = member ? pin.y : NULL,
					.hw_model = node->cfg.hw_model,
					.reply_ms = (uint32_t)c->join.reply_s * 1000U,
					.attempts = c->join.attempts};
	return 0;
}

/* The node as a pledge again, with the networks it may take. */
static int pledge_start(void)
{
	int err;

	(void)onrp_node_stop_plain(node);
	err = onrp_node_identity_set(node, onrp_node_id_temp_long_id(),
				     member ? pin.network_id : 0U);
	err = err ? err : onrp_node_start_pledge(node, &search);
	running = err == 0;
	started = false;
	unsent = false;
	return err;
}

void join_run_start(struct onrp_node *n)
{
	int err;

	node = n;
	refused = false;
	err = load();
	/* A member: any parent of its network, also one that does not
	 * announce joining (its way back in, K2). */
	search = (struct onrp_mac_pledge_search){.any = !member, .member = member};
	search_until = now_ms() + (uint32_t)n->settings.join.search_s * 1000U;
	err = err ? err : pledge_start();
	if (err) {
		LOG_ERR("join not started (%d)", err);
		memset(sk, 0, sizeof(sk));
		join_ended(n, err);
		return;
	}
	if (member) {
		LOG_INF("join: a pledge now, only network 0x%08x (its key pinned)", pin.network_id);
	} else {
		LOG_INF("join: a pledge now, every network that announces joining, for %u s",
			n->settings.join.search_s);
	}
}

/* The join ended: the pledge and the key wiped, the node as before. */
static void end(int result)
{
	running = false;
	started = false;
	onrp_pledge_wipe(&pledge);
	memset(sk, 0, sizeof(sk));
	(void)onrp_node_stop_plain(node);
	join_member_resume(node);
	join_ended(node, result);
}

void join_run_stop(void)
{
	if (running) {
		LOG_INF("join stopped");
		end(-ECANCELED);
	}
}

/* Refused or failed there: another network, if one may still come. */
static bool search_on(void)
{
	struct onrp_node_status st;
	int32_t left = (int32_t)(search_until - now_ms());

	if (member || search.n_exclude >= ONRP_MAC_PLEDGE_EXCLUDE_MAX || left <= 0 ||
	    onrp_node_status(node, &st) != 0) {
		return false;
	}
	search.exclude[search.n_exclude++] = st.network_id;
	onrp_pledge_wipe(&pledge);
	LOG_INF("join: network 0x%08x excluded, searching on for %d s", st.network_id,
		left / 1000);
	return pledge_start() == 0;
}

void join_run_on_assoc_up(void)
{
	size_t n = 0;

	if (running && (!started || unsent)) {
		/* a new run when the last message never left */
		started = onrp_pledge_start(&pledge, &pcfg, now_ms(), out, sizeof(out), &n) == 0;
		send(n);
	}
}

void join_run_on_cojp(const uint8_t *data, size_t len)
{
	size_t n = 0;
	int64_t t0 = k_uptime_get();

	if (running && started) {
		(void)onrp_pledge_rx(&pledge, data, len, now_ms(), out, sizeof(out), &n);
		LOG_INF("join: ← %u octets, %u ms", (unsigned int)len,
			(unsigned int)(k_uptime_get() - t0));
		send(n);
	}
}

int32_t join_run_wait_ms(void)
{
	int32_t d;

	if (!running) {
		return -1;
	}
	d = (int32_t)((started ? onrp_pledge_due(&pledge) : search_until) - now_ms());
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
			if (member) {
				LOG_WRN("join: no parent of network 0x%08x took it in %u s",
					pin.network_id, node->settings.join.search_s);
			} else {
				LOG_WRN("join: no network that announces joining took it in %u s",
					node->settings.join.search_s);
			}
			end(-ETIMEDOUT);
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
		join_member_take(node, &pledge);
		running = false;
		started = false;
		onrp_pledge_wipe(&pledge);
		memset(sk, 0, sizeof(sk));
		join_ended(node, 0);
		break;
	case ONRP_PLEDGE_REFUSED:
		LOG_WRN("join: refused: %s (%s)",
			onrp_cojp_status_str(onrp_pledge_response(&pledge)->status),
			onrp_pledge_response(&pledge)->reason);
		if (!search_on()) {
			refused = true;
			end(-EACCES);
		}
		break;
	case ONRP_PLEDGE_FAILED:
		LOG_WRN("join failed: %s (%d)",
			onrp_pledge_error(&pledge) == -EACCES ? "another network's join key"
			: onrp_pledge_error(&pledge) == -ETIMEDOUT ? "no answer"
								   : "error",
			onrp_pledge_error(&pledge));
		if (!search_on()) {
			end(onrp_pledge_error(&pledge));
		}
		break;
	default:
		break;
	}
}

void join_run_info(struct onrp_node_join_info *info)
{
	int32_t left = (int32_t)(search_until - now_ms());

	info->running = running;
	info->searching = running && !started;
	info->search_left_s = info->searching && left > 0 ? (uint32_t)left / 1000U : 0U;
	info->excluded = search.n_exclude;
	info->state = (uint8_t)onrp_pledge_state(&pledge);
	info->error = onrp_pledge_error(&pledge);
}
