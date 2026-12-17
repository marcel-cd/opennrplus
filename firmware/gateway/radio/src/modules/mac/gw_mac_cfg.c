// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac_cfg — the MAC configuration the FT runs on (rule C2):
 * the host's, whole. The gateway's host works it out — its
 * starting values with the cloud's changes on top — and sends every field
 * it knows (`!C`, doc/gateway/host-link.org). A field it does not send is
 * one its firmware was built before: the radio takes the value its own
 * build has for it (onrp_mac_cfg_defaults()) and says which ones
 * (`mac status`, the log) — a radio updated before its host keeps the
 * network up. A `!C` without a version is none. It replaces the
 * configuration as a whole: checked (onrp_mac_cfg_validate()) and applied
 * at runtime if the FT runs (onrp_mac_config_set(): new beacon periods
 * from the next Cluster Beacon on), else kept for its start — which
 * waits for it (gw_mac.c). One that fails leaves what the radio has, or none. An empty
 * `!C`: the host has none (the gateway left its cloud) — forgotten.
 *
 * Not from the message: radio.channel (the channel comes with `!F`), and
 * an airtime profile's field without an entry — the profiles are this
 * stack's code (cfg_airtime_std.c), the entries what the network set; one
 * for a profile this firmware lacks is skipped. What a running network
 * cannot change (MCS, door, security mode, a profile's length: the
 * settings file) has no field. A `mac set` on the shell holds
 * until the next `!C`.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <onrp/mac/config.h>
#include <onrp/mac/config_pb.h>
#include <onrp/node_net.h>
#include <tybus/tybus.h>

#include "events.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

/* cfg and why there is none: written on the tybus thread (and by `mac
 * set`), read by the shell and the settings report. */
static K_MUTEX_DEFINE(lock);
static struct onrp_mac_cfg cfg; /* the host's; valid while missing == NULL */
static const char *missing = "none from the host yet";
static const char *refused_why; /* of the last `!C` that failed; NULL: none failed since */
static unsigned int absent;     /* fields the last `!C` taken lacked: the build's values */
static const char *absent_first;
static bool seen;               /* a `!C` was looked at (tybus thread) */

bool gw_mac_cfg_get(struct onrp_mac_cfg *out)
{
	bool have;

	k_mutex_lock(&lock, K_FOREVER);
	have = missing == NULL;
	if (have && out != NULL) {
		*out = cfg;
	}
	k_mutex_unlock(&lock);
	return have;
}

unsigned int gw_mac_cfg_absent(const char **first)
{
	unsigned int n;

	k_mutex_lock(&lock, K_FOREVER);
	n = missing == NULL ? absent : 0U;
	if (first != NULL) {
		*first = n != 0U ? absent_first : NULL;
	}
	k_mutex_unlock(&lock);
	return n;
}

const char *gw_mac_cfg_missing(const char **refused)
{
	if (refused != NULL) {
		*refused = refused_why;
	}
	return missing;
}

int gw_mac_cfg_give(struct onrp_node *n, uint16_t channel, const char **why)
{
	int err = -ENODATA;

	k_mutex_lock(&lock, K_FOREVER);
	if (missing == NULL) {
		cfg.radio.channel = channel; /* `!F`'s; 0 = scan band 1 */
		err = onrp_node_settings_set(n, &cfg, why);
	}
	k_mutex_unlock(&lock);
	return err;
}

int gw_mac_cfg_key_set(const char *key, int32_t value, const char **why)
{
	struct onrp_mac_cfg next;
	int err = -ENODATA;

	k_mutex_lock(&lock, K_FOREVER);
	if (missing == NULL) {
		next = cfg;
		err = onrp_mac_cfg_key_set(&next, key, value);
		err = err ? err : gw_mac_cfg_apply(&next, why);
		if (err == 0) {
			cfg = next;
		}
	} else if (why != NULL) {
		*why = "no MAC configuration from the host (`!C`) to change";
	}
	k_mutex_unlock(&lock);
	return err;
}

int gw_mac_cfg_key_get(const char *key, int32_t *value)
{
	int err = -ENODATA;

	k_mutex_lock(&lock, K_FOREVER);
	if (missing == NULL) {
		err = onrp_mac_cfg_key_get(&cfg, key, value);
	}
	k_mutex_unlock(&lock);
	return err;
}

static void refused(uint32_t version, const char *why)
{
	bool have = gw_mac_cfg_get(NULL);

	refused_why = why;
	LOG_ERR("MAC configuration v%u refused: %s — %s", version, why,
		have ? "kept the one the radio has" : "the radio has none, the MAC stays down");
}

/* An empty `!C`: the host has no configuration (it left its cloud, with
 * an all-zero `!F`). Nothing to run on: an FT still running stops. */
static void forget(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	memset(&cfg, 0, sizeof(cfg));
	missing = "the host has none (an empty `!C`)";
	k_mutex_unlock(&lock);
	refused_why = NULL;
	LOG_INF("MAC configuration: none — the host has none any more");
	gw_mac_follow();
	gw_settings_announce(); /* no running values any more */
}

/* The link's last `!C` (tybus thread). */
static void take(void)
{
	static uint8_t buf[ONRP_MAC_CFG_PB_MAX];
	static onrp_cfg_MacConfig m;
	static struct onrp_mac_cfg next;
	const char *why = NULL, *lacks_first = NULL;
	int n = link_mac_cfg_get(buf, sizeof(buf));
	int skipped;
	unsigned int dropped = 0, lacks;

	if (n < 0) {
		return; /* none came */
	}
	seen = true;
	if (n == 0) {
		forget();
		return;
	}
	if (onrp_mac_cfg_pb_decode(buf, (size_t)n, &m) != 0) {
		refused(0, "it does not decode");
		return;
	}
	if (!m.has_version) {
		refused(0, "it has no version");
		return;
	}
	/* Every field from the message (C2); one the host's firmware does
	 * not know yet: this build's value. */
	lacks = onrp_mac_cfg_pb_absent(&m, &lacks_first);
	onrp_mac_cfg_defaults(&next);
	skipped = onrp_mac_cfg_from_pb(&next, &m);
	if (skipped < 0 && m.airtime_count > 0) {
		/* The host checked every other field with the same code; the
		 * airtime profiles are this firmware's own, and an entry it
		 * cannot take must not keep the network down: without the
		 * entries the profiles run on their own values. */
		dropped = m.airtime_count;
		m.airtime_count = 0;
		onrp_mac_cfg_defaults(&next);
		skipped = onrp_mac_cfg_from_pb(&next, &m);
	}
	if (skipped < 0) {
		refused(m.version, "a value out of its range");
		return;
	}
	/* `!F`'s: of the last start, until the next one names it again. */
	next.radio.channel = gw_mac_cfg_get(NULL) ? cfg.radio.channel : 0U;
	if (gw_mac_cfg_apply(&next, &why) != 0) {
		refused(m.version, why != NULL ? why : "invalid");
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	cfg = next;
	missing = NULL;
	absent = lacks;
	absent_first = lacks_first;
	k_mutex_unlock(&lock);
	refused_why = NULL;
	if (lacks > 0U) {
		LOG_WRN("MAC configuration v%u: %u setting(s) the host does not send (%s%s) — "
			"this firmware's values; update the host",
			m.version, lacks, lacks_first, lacks > 1U ? ", ..." : "");
	}
	if (dropped > 0U) {
		LOG_ERR("MAC configuration v%u: its %u airtime setting(s) not taken (one out of "
			"its range, or too many) — the profiles run on their own values",
			m.version, dropped);
	}
	if (skipped > 0) {
		/* Another firmware's profiles: the rest still counts. */
		LOG_WRN("MAC configuration v%u: %d airtime setting(s) for profiles this firmware "
			"lacks — skipped", m.version, skipped);
	}
	LOG_INF("MAC configuration v%u (%d octets): %s", m.version, n,
		gw_mac_running() ? "applied" : "for the start");
	gw_mac_follow();        /* a start that waited for it */
	gw_settings_announce(); /* its running values to the cloud */
}

static void on_mac_cfg(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	take();
}

/* One that came before this module listened is taken with the radio's
 * start, as the link's last `!F` is. */
static void on_phy_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	if (!seen) {
		take();
	}
}

static const TyBusStateTableRow table[] = {
	{NULL, LINK_EVENT_MAC_CFG, NULL, on_mac_cfg, NULL, NULL, false},
	{NULL, APP_EVENT_PHY_UP, NULL, on_phy_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_mac_cfg", table, TB_ROW_COUNT(table), NULL);

void gw_mac_cfg_init(void)
{
	tyBusSubscribe(&sub);
}
