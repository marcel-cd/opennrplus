// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_settings — what the radio was built with, to the cloud (plan 4.10b,
 * doc/stack/settings.org), which keeps no copy: the settings file's name,
 * the network's fixed settings and every runtime key — the file's value
 * (the stack's initial configuration), the running one (gw_mac_cfg()),
 * its safe range or allowed values (onrp_mac_cfg_key_range()) — as
 * onrp.settings.Settings parts in `!S` frames (link/settings.c), packed
 * as many keys as fit a frame. After every `!V` and after a
 * configuration was applied. Its own lock: the link work queue and the
 * tybus thread call it.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_encode.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/config.h>

#include "gw_mac.h"
#include "link.h"
#include "settings_001.pb.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

#define PARTS_MAX 16U

static K_MUTEX_DEFINE(lock);
static struct onrp_mac_cfg initial; /* the settings file's */
static onrp_settings_Settings msg;
static onrp_settings_Key key;
static unsigned int span[2]; /* the keys of the part: [from, to) */
static uint8_t buf[LINK_SETTINGS_PART_MAX];

/* Key i of the report (the stack's keys the cloud may set); false past
 * the last. */
static bool key_at(unsigned int i, onrp_settings_Key *k)
{
	struct onrp_mac_cfg_key_range r;
	const char *name;
	unsigned int n = 0;

	for (unsigned int j = 0; (name = onrp_mac_cfg_key_name(j)) != NULL; j++) {
		if (onrp_mac_cfg_key_range(name, &r) != 0 || n++ != i) {
			continue; /* "version" is no key the cloud sets */
		}
		memset(k, 0, sizeof(*k));
		strncpy(k->name, name, sizeof(k->name) - 1U);
		(void)onrp_mac_cfg_key_get(&initial, k->name, &k->initial);
		(void)onrp_mac_cfg_key_get(gw_mac_cfg(), k->name, &k->value);
		k->min = r.min;
		k->max = r.max;
		for (unsigned int c = 0; r.codes != ONRP_MAC_CODE_COUNT && c < 64U &&
					 k->allowed_count < ARRAY_SIZE(k->allowed);
		     c++) {
			int32_t v;

			if (onrp_mac_code_value((enum onrp_mac_code)r.codes, (uint8_t)c, &v) == 0) {
				k->allowed[k->allowed_count++] = v;
			}
		}
		return true;
	}
	return false;
}

static bool enc_keys(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	ARG_UNUSED(arg);
	for (unsigned int i = span[0]; i < span[1] && key_at(i, &key); i++) {
		if (!pb_encode_tag_for_field(s, f) ||
		    !pb_encode_submessage(s, onrp_settings_Key_fields, &key)) {
			return false;
		}
	}
	return true;
}

/* The part with keys [from, to); the first carries the name and the
 * fixed settings. */
static void fill(bool first, unsigned int from, unsigned int to)
{
	memset(&msg, 0, sizeof(msg));
	if (first) {
		strncpy(msg.conf_name, CONFIG_ONRP_CONF_NAME, sizeof(msg.conf_name) - 1U);
		msg.has_fixed = true;
		msg.fixed = (onrp_settings_Fixed){
			.mcs = CONFIG_ONRP_NET_MCS,
			.part_len = CONFIG_ONRP_NET_PART_LEN,
			.door = CONFIG_ONRP_NET_DOOR,
			.security = CONFIG_ONRP_NET_SECURITY,
			.rx_max_len = CONFIG_ONRP_PHY_RX_MAX_LEN,
			.sdu_max = CONFIG_ONRP_NET_SDU_MAX,
			.tx_bufs = CONFIG_ONRP_NET_TX_BUFS,
			.rx_bufs = CONFIG_ONRP_NET_RX_BUFS,
		};
	}
	span[0] = from;
	span[1] = to;
	msg.keys.funcs.encode = enc_keys;
}

static size_t size_of(bool first, unsigned int from, unsigned int to)
{
	size_t n = SIZE_MAX;

	fill(first, from, to);
	return pb_get_encoded_size(&n, onrp_settings_Settings_fields, &msg) ? n : SIZE_MAX;
}

void gw_settings_announce(void)
{
	unsigned int bound[PARTS_MAX + 1U], parts = 0, n = 0, from = 0;

	k_mutex_lock(&lock, K_FOREVER);
	onrp_mac_cfg_defaults(&initial);
	while (key_at(n, &key)) {
		n++;
	}
	do {
		unsigned int to = from < n ? from + 1U : n;

		while (to < n && size_of(parts == 0U, from, to + 1U) <= sizeof(buf)) {
			to++;
		}
		bound[parts++] = from;
		from = to;
	} while (from < n && parts < PARTS_MAX);
	bound[parts] = n;
	for (unsigned int p = 0; p < parts; p++) {
		pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));

		fill(p == 0U, bound[p], bound[p + 1U]);
		if (!pb_encode(&out, onrp_settings_Settings_fields, &msg) ||
		    link_settings_send((uint8_t)p, (uint8_t)parts, buf, out.bytes_written) != 0) {
			LOG_WRN("settings: part %u of %u not sent", p, parts);
		}
	}
	k_mutex_unlock(&lock);
	LOG_DBG("settings: %u key(s) in %u part(s)", n, parts);
}

void gw_settings_init(void)
{
	link_settings_set(gw_settings_announce);
}
