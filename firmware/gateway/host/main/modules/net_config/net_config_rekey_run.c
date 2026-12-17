// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_rekey_run.c
 * @brief When the owner's key changes start and move on (K2; the phases:
 *        net_config_rekey.c, the decisions: rekey_step.h).
 *
 * Started by a node removed (join_remove()), the page's or the shell's
 * "change keys", the cloud's NetworkConfig.rekey_requests above the count
 * taken. An owner with followers (NetworkConfig.followers) starts none
 * while one of them is away (followers_away) or it has no session with
 * its cloud: the new keys reach a follower's nodes only through the cloud.
 * The start waits (in NVS) and goes when all are reached again — checked
 * at every NetworkConfig, every broker connect and every tick. A key
 * change under way goes on. Without a cloud there are no followers.
 *
 * A tick every 5 s (an esp_timer; the work on the bus task) moves a phase
 * on: the switch once every node of the registry holds the next pair (the
 * Key Index of its join record), at the latest rekey.switch_s after the
 * start; the end rekey.grace_s after the switch — both from the network's
 * MAC configuration (C2). A follower runs none: its keys come from the
 * owner through the cloud.
 */

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_server.h"
#include "modules/mqtt/mqtt.h"
#include "net_config.h"
#include "net_config_priv.h"
#include "net_config_rekey_priv.h"
#include "rekey_step.h"

static const char *TAG = "net_config";

#define TICK_US (5LL * 1000000LL)

TB_EVENT_NAME(NETCFG, REKEY_TICK);

static esp_timer_handle_t s_timer;

static bool may_start(const rekey_rec_t *r)
{
	return rekey_may_start(r->followers, r->away, mqtt_is_connected());
}

/* Under the lock: a start that waited goes now if it may. */
static void go_if_reached(void)
{
	rekey_rec_t *r = net_config_rekey_rec();
	char why[NET_CONFIG_REASON_MAX];

	if (r->pending != 0u && net_config_role() == NET_CONFIG_OWNER && may_start(r)) {
		strlcpy(why, r->pending_reason, sizeof(why));
		ESP_LOGI(TAG, "key change: every follower is reached, it starts (%s)", why);
		(void)net_config_rekey_begin(why);
	}
}

/* Under the lock: now, or waiting for the followers. */
static esp_err_t start(const char *reason)
{
	rekey_rec_t *r = net_config_rekey_rec();
	net_config_net_t net;
	bool have = net_config_net_get(&net);

	memset(&net, 0, sizeof(net));
	if (net_config_role() != NET_CONFIG_OWNER || !have) {
		return ESP_ERR_INVALID_STATE;
	}
	if (may_start(r)) {
		return net_config_rekey_begin(reason);
	}
	r->pending = 1u;
	strlcpy(r->pending_reason, reason, sizeof(r->pending_reason));
	net_config_rekey_save();
	ESP_LOGW(TAG, "key change waits (%s): %u of %u follower(s) away%s", reason,
		 (unsigned)r->away, (unsigned)r->followers,
		 mqtt_is_connected() ? "" : ", no session with the cloud");
	return ESP_ERR_NOT_FINISHED;
}

esp_err_t net_config_rekey_start(const char *reason)
{
	net_config_lock();
	esp_err_t err = start(reason);

	net_config_unlock();
	return err;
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

void net_config_rekey_requests(uint32_t asked)
{
	rekey_rec_t *r = net_config_rekey_rec();

	net_config_lock();
	bool go = r->known != 0u && asked > r->requests;

	if (r->known == 0u || asked != r->requests) {
		r->known = 1u;
		r->requests = asked;
		net_config_rekey_save();
		net_config_state_changed();
	}
	if (go) {
		(void)start("asked for in the cloud");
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
	go_if_reached();
	net_config_unlock();
}

struct hold {
	uint8_t next;
	bool all;
};

static bool hold_visit(const join_registry_entry_t *e, void *user)
{
	struct hold *h = user;
	uint8_t held;

	h->all = join_server_node_holds(e->long_rd_id, &held) && held == h->next;
	return h->all;
}

/* Every node of the registry holds the next pair (none: all do). */
static bool all_hold(void)
{
	net_config_keys_t k;
	struct hold h = {.all = true};

	net_config_keys_get(&k);
	h.next = rekey_next(k.seal_index);
	memset(&k, 0, sizeof(k));
	join_registry_iter(hold_visit, &h);
	return h.all;
}

static void on_tick(const TyBusEvent *e)
{
	rekey_rec_t *r = net_config_rekey_rec();
	struct onrp_mac_cfg c;

	(void)e;
	net_config_lock();
	if (net_config_role() == NET_CONFIG_OWNER && r->phase != REKEY_NONE) {
		rekey_phase_t ph = (rekey_phase_t)r->phase;
		bool all = ph == REKEY_HANDING_OUT && all_hold();

		net_config_cfg(&c);
		switch (rekey_step(ph, net_config_rekey_age_s(), all, c.rekey.switch_s,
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
