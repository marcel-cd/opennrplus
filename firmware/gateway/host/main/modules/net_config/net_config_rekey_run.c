// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_rekey_run.c
 * @brief When the owner's key changes start and move on (K2; the phases:
 *        net_config_rekey.c, the decisions: rekey_step.h).
 *
 * Started by a node removed (join_remove()), the page's or the shell's
 * "change keys", the cloud's NetworkConfig.rekey_requests above the count
 * taken. A start waits (in NVS) while it could not reach every node
 * (rekey_waits()):
 *   - the gateway has a cloud and no session with it: the join server
 *     sends no update then, no node would get the keys;
 *   - an owner with followers (NetworkConfig.followers) and one of them is
 *     away (followers_away): the new keys reach its nodes only through the
 *     cloud;
 *   - the last change is in its grace and a node has not changed over
 *     yet, or there are followers: their nodes are not known here.
 * It goes by itself once nothing holds it back — checked at every
 * NetworkConfig, every broker connect and every tick, and when the cloud
 * is let go of. A gateway without a cloud waits for no one.
 *
 * A tick every 5 s (an esp_timer; the work on the bus task) moves a phase
 * on: the switch once every node of the registry holds the next pair (the
 * Key Index of its join record), at the latest rekey.switch_s after the
 * start; the end rekey.grace_s after the switch — both from the network's
 * MAC configuration (C2), both counted only while the nodes can be sent
 * updates (rekey_stands()): a phase under way stands still while the
 * cloud or a follower is away. A follower runs none: its keys come from
 * the owner through the cloud.
 */

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "net_config.h"
#include "net_config_priv.h"
#include "net_config_rekey_priv.h"
#include "rekey_step.h"

static const char *TAG = "net_config";

#define TICK_US (5LL * 1000000LL)

TB_EVENT_NAME(NETCFG, REKEY_TICK);

static esp_timer_handle_t s_timer;

/* The nodes of the registry, by their join records. */
struct nodes {
	rekey_phase_t phase;
	uint8_t seal;
	bool done; /* every one has what the phase gives it (none: so) */
};

static bool nodes_visit(const join_registry_entry_t *e, void *user)
{
	struct nodes *n = user;
	uint8_t holds, seals;

	(void)join_server_node_keys(e->long_rd_id, &holds, &seals);
	n->done = rekey_node_done(n->phase, holds, seals, n->seal);
	return n->done; /* until the first that is not */
}

static bool all_done(rekey_phase_t phase)
{
	struct nodes n = {.phase = phase, .done = true};
	net_config_keys_t k;

	if (!join_server_is_up()) {
		return false; /* not known yet */
	}
	net_config_keys_get(&k);
	n.seal = k.seal_index;
	memset(&k, 0, sizeof(k));
	join_registry_iter(nodes_visit, &n);
	return n.done;
}

/* Under the lock: what a start waits for now. A network without a node is
 * told to no one. */
static rekey_wait_t waits(const rekey_rec_t *r)
{
	bool nobody = r->followers == 0u && join_registry_count() == 0u;

	return rekey_waits(nobody || join_server_may_send(), r->followers, r->away,
			   r->phase == REKEY_GRACE &&
				   (r->followers != 0u || !all_done(REKEY_GRACE)));
}

/* Under the lock: what the phase's time stands still for, REKEY_GO: it
 * runs; *done: every node has what it gives (looked at only where it
 * counts). */
static rekey_wait_t stands(const rekey_rec_t *r, bool *done)
{
	bool may_send = join_server_may_send();
	rekey_phase_t ph = (rekey_phase_t)r->phase;

	*done = (ph == REKEY_HANDING_OUT || !may_send) && all_done(ph);
	return rekey_stands(may_send, r->followers, r->away, *done);
}

void net_config_rekey_where(net_config_rekey_t *out)
{
	const rekey_rec_t *r = net_config_rekey_rec();
	bool done;

	out->waits_for = r->pending != 0u ? (uint8_t)waits(r) : (uint8_t)REKEY_GO;
	out->stands_for = r->phase != REKEY_NONE ? (uint8_t)stands(r, &done) : (uint8_t)REKEY_GO;
}

/* Under the lock: a start that waited goes now if it may. */
static void go_if_reached(void)
{
	rekey_rec_t *r = net_config_rekey_rec();
	char why[NET_CONFIG_REASON_MAX];

	if (r->pending != 0u && net_config_role() == NET_CONFIG_OWNER && join_server_is_up() &&
	    waits(r) == REKEY_GO) {
		strlcpy(why, r->pending_reason, sizeof(why));
		ESP_LOGI(TAG, "key change: nothing holds it back any more, it starts (%s)", why);
		(void)net_config_rekey_begin(why);
	}
}

/* Under the lock: a start that waits, in NVS. Also of one that goes right
 * away: a power loss before its keys are stored does not lose it. */
static void note(const char *reason)
{
	rekey_rec_t *r = net_config_rekey_rec();

	if (r->pending == 0u || strncmp(r->pending_reason, reason,
					sizeof(r->pending_reason) - 1U) != 0) {
		r->pending = 1u;
		strlcpy(r->pending_reason, reason, sizeof(r->pending_reason));
		net_config_rekey_save();
	}
}

/* Under the lock: now, or waiting. */
static esp_err_t start(const char *reason)
{
	rekey_rec_t *r = net_config_rekey_rec();
	net_config_net_t net;
	bool have = net_config_net_get(&net);
	rekey_wait_t w;

	memset(&net, 0, sizeof(net));
	if (net_config_role() != NET_CONFIG_OWNER || !have) {
		return ESP_ERR_INVALID_STATE;
	}
	note(reason);
	w = waits(r);
	if (w == REKEY_GO && join_server_is_up() && net_config_rekey_begin(reason) == ESP_OK) {
		return ESP_OK;
	}
	ESP_LOGW(TAG, "key change waits (%s): %s (%u of %u follower(s) away)", reason,
		 rekey_waits_str(w), (unsigned)r->away, (unsigned)r->followers);
	return ESP_ERR_NOT_FINISHED;
}

esp_err_t net_config_rekey_start(const char *reason)
{
	net_config_lock();
	esp_err_t err = start(reason);

	net_config_unlock();
	return err;
}

void net_config_rekey_due(const char *reason)
{
	net_config_lock();
	if (net_config_role() == NET_CONFIG_OWNER) {
		note(reason);
	}
	net_config_unlock();
}

void net_config_rekey_followers(uint32_t followers, uint32_t away)
{
	rekey_rec_t *r = net_config_rekey_rec();

	net_config_lock();
	followers = followers > UINT16_MAX ? UINT16_MAX : followers;
	away = away > followers ? followers : away;
	if (r->followers != followers || r->away != away) {
		r->followers = (uint16_t)followers;
		r->away = (uint16_t)away;
		net_config_rekey_save();
	}
	go_if_reached();
	net_config_unlock();
}

#define ASKED "asked for in the cloud"

void net_config_rekey_requests(uint32_t asked)
{
	rekey_rec_t *r = net_config_rekey_rec();

	net_config_lock();
	bool go = r->known != 0u && asked > r->requests;

	if (r->known == 0u || asked != r->requests) {
		r->known = 1u;
		r->requests = asked;
		if (go) {
			r->pending = 1u; /* with the count: neither without the other */
			strlcpy(r->pending_reason, ASKED, sizeof(r->pending_reason));
		}
		net_config_rekey_save();
		net_config_state_changed();
	}
	if (go) {
		(void)start(ASKED);
	}
	net_config_unlock();
}

void net_config_rekey_cloud_gone(void)
{
	rekey_rec_t *r = net_config_rekey_rec();

	net_config_lock();
	if (r->known != 0u || r->requests != 0u || r->followers != 0u || r->away != 0u) {
		/* Its count and its followers were that cloud's; without a
		 * cloud none hold a start back. */
		r->known = 0u;
		r->requests = 0u;
		r->followers = 0u;
		r->away = 0u;
		net_config_rekey_save();
	}
	go_if_reached(); /* without a cloud the nodes can be sent updates again */
	net_config_unlock();
}

static void on_tick(const TyBusEvent *e)
{
	rekey_rec_t *r = net_config_rekey_rec();
	struct onrp_mac_cfg c;
	bool done;

	(void)e;
	if (!join_server_is_up()) {
		return; /* the nodes are not known yet */
	}
	net_config_lock();
	net_config_rekey_save_missed();
	if (net_config_role() == NET_CONFIG_OWNER && r->phase != REKEY_NONE) {
		bool on = stands(r, &done) == REKEY_GO;
		uint32_t ran_s = net_config_rekey_ran_s(on);

		net_config_cfg(&c);
		switch (rekey_step((rekey_phase_t)r->phase, on, ran_s, done, c.rekey.switch_s,
				   c.rekey.grace_s)) {
		case REKEY_SWITCH:
			net_config_rekey_switch();
			break;
		case REKEY_DONE:
			net_config_rekey_finish();
			break;
		default:
			break;
		}
	}
	go_if_reached();
	net_config_unlock();
}

static void on_connected(const TyBusEvent *e)
{
	(void)e;
	net_config_lock();
	go_if_reached();
	net_config_unlock();
}

static void timer_cb(void *arg)
{
	(void)arg;
	tyBusPublish(NETCFG_EVENT_REKEY_TICK, NULL, 0);
}

static const TyBusStateTableRow kTable[] = {
	{NULL, NETCFG_EVENT_REKEY_TICK, NULL, on_tick, NULL, NULL, false},
	{NULL, BROKER_EVENT_CONNECTED, NULL, on_connected, NULL, NULL, false},
};

static TyBusSubscriber s_sub =
	TB_SUBSCRIBER("net_config_rekey", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t net_config_rekey_run_init(void)
{
	const esp_timer_create_args_t args = {.callback = timer_cb, .name = "rekey"};
	esp_err_t err;

	tyBusSubscribe(&s_sub);
	err = esp_timer_create(&args, &s_timer);
	return err == ESP_OK ? esp_timer_start_periodic(s_timer, TICK_US) : err;
}
