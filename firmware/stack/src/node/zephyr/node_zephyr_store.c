// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node on Zephyr: what it keeps across restarts, in Zephyr's settings
 * (CONFIG_ONRP_NODE_STORE). Tree "mac":
 *
 *   mac/keys  the MAC key pairs (S1, K2). v1: one pair, Key Index 0 —
 *             cipher, integrity (16 octets each); v2: 2, n,
 *             the slot that seals, then two × {Key Index, cipher,
 *             integrity}. Written as v2; boards keep what the node app
 *             stored before.
 *   mac/cost  a member's own cost (rule A1), 1 octet.
 *   mac/routed  a node its cell routed for (rule E1,
 *             onrp_node_routed_for()), Long RD ID, 4 octets; none: not
 *             stored.
 *   mac/cfg   the settings as onrp.cfg.MacConfig (rule C2):
 *             only what differs from the build, never the channel (the
 *             app's or the parent's) — a firmware with other defaults
 *             still takes it (CONFIG_ONRP_MAC_CONFIG_PB).
 *
 * The keys are never logged. Deleting overwrites nothing on plain flash
 * (NVS marks the entry deleted): protected storage replaces it later
 * (doc/stack/mac.org, open points).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <onrp/node.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>
#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
#include <onrp/mac/config_pb.h>
#endif

#include "node_zephyr_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#if defined(CONFIG_ONRP_NODE_STORE)

#define KEY_LEN     16U
#define KEYS_V1_LEN (2U * KEY_LEN)
#define KEYS_VER    2U
#define PAIR_LEN    (1U + 2U * KEY_LEN)
#define KEYS_LEN    (3U + 2U * PAIR_LEN)

static uint8_t keys[KEYS_LEN];
static size_t keys_len;
static uint8_t cost;
static bool have_cost;
static uint32_t routed;
static bool loading;
#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
static uint8_t cfg_pb[ONRP_MAC_CFG_PB_MAX];
static size_t cfg_len;
#endif

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;

	if (settings_name_steq(name, "keys", &next) && next == NULL) {
		keys_len = 0;
		if ((len == KEYS_V1_LEN || len == KEYS_LEN) &&
		    read_cb(cb_arg, keys, len) == (ssize_t)len) {
			keys_len = len;
		}
		return keys_len != 0 ? 0 : -EINVAL;
	}
	if (settings_name_steq(name, "routed", &next) && next == NULL) {
		return len == sizeof(routed) && read_cb(cb_arg, &routed, len) == (ssize_t)len
			       ? 0
			       : -EINVAL;
	}
	if (settings_name_steq(name, "cost", &next) && next == NULL) {
		have_cost = len == 1U && read_cb(cb_arg, &cost, 1) == 1;
		return have_cost ? 0 : -EINVAL;
	}
#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
	if (settings_name_steq(name, "cfg", &next) && next == NULL) {
		cfg_len = len <= sizeof(cfg_pb) && read_cb(cb_arg, cfg_pb, len) == (ssize_t)len
				  ? len
				  : 0U;
		return 0;
	}
#endif
	/* `mac power`, stored here by a firmware before it moved to
	 * "bench/power" (node_bench.c): passed over. As an unknown name it
	 * gave "set-value failure ... mac/power error(-2)" at every start. */
	if (strcmp(name, "power") == 0) {
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(onrp_node, "mac", NULL, on_set, NULL, NULL);

#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
/* For both: give_cfg() before the first start, cfg_of() on the node's
 * thread after it (680 octets). */
static onrp_cfg_MacConfig m;

/* The stored settings onto the build's (before the first start). */
static void give_cfg(struct onrp_node *n)
{
	struct onrp_mac_cfg c;
	const char *why = NULL;
	int err = onrp_mac_cfg_pb_decode(cfg_pb, cfg_len, &m);

	onrp_mac_cfg_defaults(&c);
	err = err ? err : onrp_mac_cfg_from_pb(&c, &m);
	err = err < 0 ? err : onrp_node_settings_set(n, &c, &why);
	if (err) {
		LOG_WRN("stored settings not taken (%d, %s): the build's", err, why ? why : "");
	} else {
		LOG_INF("settings v%u from flash", c.version);
	}
}

/* What differs from the build, without the channel; 0: nothing differs. */
static size_t cfg_of(const struct onrp_mac_cfg *s, uint8_t *out, size_t cap)
{
	struct onrp_mac_cfg base;
	int n;

	onrp_mac_cfg_defaults(&base);
	onrp_mac_cfg_diff_pb(s, &base, &m);
	m.radio.has_channel = false;
	m.has_radio = m.radio.has_tx_power_dbm;
	n = onrp_mac_cfg_pb_encode(&m, out, cap);
	return n > 0 ? (size_t)n : 0U;
}
#endif

/* The stored pairs into the node; 0 or -EINVAL. */
static int give_keys(struct onrp_node *n)
{
	const uint8_t *p;
	uint8_t cnt, seal;
	int err = 0;

	if (keys_len == KEYS_V1_LEN) {
		return onrp_node_keys_set(n, 0, &keys[0], &keys[KEY_LEN]);
	}
	cnt = keys[1];
	seal = keys[2];
	if (keys[0] != KEYS_VER || cnt > 2U || (cnt > 0U && seal >= cnt)) {
		return -EINVAL;
	}
	for (uint8_t i = 0; i < cnt && err == 0; i++) {
		p = &keys[3U + i * PAIR_LEN];
		err = onrp_node_keys_set(n, p[0], &p[1], &p[1 + KEY_LEN]);
	}
	if (err == 0 && cnt > 0U) {
		err = onrp_node_keys_use(n, keys[3U + seal * PAIR_LEN]);
	}
	return err;
}

void node_zephyr_store_load(struct onrp_node *n)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("mac");
	}
	if (err) {
		LOG_ERR("settings failed (%d): keys in RAM only", err);
		return;
	}
	loading = true; /* what it gives now is stored already */
	if (keys_len != 0 && give_keys(n) != 0) {
		LOG_WRN("stored MAC keys unreadable: set them again");
	}
	if (have_cost && n->cfg.role == ONRP_NODE_ROLE_NODE) {
		(void)onrp_node_route_cost_set(n, cost);
	}
	if (routed != 0U && n->cfg.role == ONRP_NODE_ROLE_NODE) {
		(void)onrp_node_routed_for_set(n, routed);
	}
#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
	if (cfg_len != 0U) {
		give_cfg(n);
	}
#endif
	loading = false;
	memset(keys, 0, sizeof(keys));
}

void node_zephyr_store_save(void *ctx)
{
	struct onrp_node *n = ctx;
	uint8_t v[KEYS_LEN] = {KEYS_VER};
	uint8_t c;
	uint32_t r;
	int err;

	if (loading || n == NULL) {
		return;
	}
	onrp_node_lock(n);
	for (unsigned int i = 0; i < 2U; i++) {
		uint8_t *p = &v[3U + v[1] * PAIR_LEN];

		if (!n->key[i].valid) {
			continue;
		}
		if ((int)i == n->seal) {
			v[2] = v[1];
		}
		p[0] = n->key[i].index;
		memcpy(&p[1], n->key[i].cipher, KEY_LEN);
		memcpy(&p[1 + KEY_LEN], n->key[i].integrity, KEY_LEN);
		v[1]++;
	}
	c = n->own_cost;
	r = n->routed_for;
	onrp_node_unlock(n);

	err = v[1] != 0U ? settings_save_one("mac/keys", v, sizeof(v))
			 : settings_delete("mac/keys");
	memset(v, 0, sizeof(v));
	if (err == 0 && n->cfg.role == ONRP_NODE_ROLE_NODE) {
		err = settings_save_one("mac/cost", &c, sizeof(c));
	}
	if (err == 0 && n->cfg.role == ONRP_NODE_ROLE_NODE) {
		err = r != 0U ? settings_save_one("mac/routed", &r, sizeof(r))
			      : settings_delete("mac/routed");
	}
#if defined(CONFIG_ONRP_MAC_CONFIG_PB)
	if (err == 0) {
		struct onrp_mac_cfg s;

		onrp_node_lock(n);
		s = n->settings;
		onrp_node_unlock(n);
		cfg_len = cfg_of(&s, cfg_pb, sizeof(cfg_pb));
		err = cfg_len != 0U ? settings_save_one("mac/cfg", cfg_pb, cfg_len)
				    : settings_delete("mac/cfg");
	}
#endif
	if (err) {
		LOG_ERR("keeping the node's state failed (%d)", err);
	}
}

#else /* !CONFIG_ONRP_NODE_STORE */

void node_zephyr_store_load(struct onrp_node *n)
{
	ARG_UNUSED(n);
}

void node_zephyr_store_save(void *ctx)
{
	ARG_UNUSED(ctx);
}

#endif
