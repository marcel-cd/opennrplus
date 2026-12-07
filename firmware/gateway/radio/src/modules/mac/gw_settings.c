// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_settings — what the radio was built with and what it runs, to the
 * cloud (plan 4.10b, 4.5d-3a; doc/stack/settings.org), which keeps no
 * copy: the settings file's name, the network's fixed settings and the
 * MAC configuration as onrp.cfg.MacConfig, each a whole message — the
 * running one (gw_mac_cfg_get(): the host's `!C`; none yet: left out),
 * the safe range (onrp_mac_cfg_range_pb()) — and the values of each field
 * with a code table (onrp_mac_cfg_coded_pb()). Not the starting values
 * of the changeable settings: they are the host's, which adds them
 * (rule C2). As onrp.settings.Settings pieces, as many as fit a `!S`
 * part (link/settings.c): each piece is a Settings of its own, so a part
 * — and all of them one after the other — is one too, every singular
 * field in one piece. After every `!V` and after a configuration was
 * applied. Its own lock: the link work queue and the tybus thread call
 * it.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_encode.h>

#include <onrp/mac/config.h>
#include <onrp/mac/config_pb.h>

#include "gw_mac.h"
#include "link.h"
#include "settings_001.pb.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

#define PARTS_MAX 16U

/* The pieces: the head, the three configurations, then the coded fields. */
enum { P_HEAD, P_VALUE, P_MIN, P_MAX, P_CODED };

static K_MUTEX_DEFINE(lock);
static struct onrp_mac_cfg value; /* the running one, as this report began */
static bool have_value;
static onrp_settings_Settings msg;
static onrp_cfg_MacConfig mac;
static onrp_cfg_Coded coded;
static uint8_t buf[LINK_SETTINGS_PART_MAX];

static bool enc_mac(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	ARG_UNUSED(arg);
	return pb_encode_tag_for_field(s, f) &&
	       pb_encode_submessage(s, onrp_cfg_MacConfig_fields, &mac);
}

static bool enc_coded(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	ARG_UNUSED(arg);
	return pb_encode_tag_for_field(s, f) &&
	       pb_encode_submessage(s, onrp_cfg_Coded_fields, &coded);
}

/* Piece i into msg; false past the last. */
static bool piece(unsigned int i)
{
	memset(&msg, 0, sizeof(msg));
	switch (i) {
	case P_HEAD:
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
		return true;
	case P_VALUE:
		/* Without a configuration from the host: an empty piece. */
		if (have_value) {
			onrp_mac_cfg_to_pb(&value, &mac);
			msg.mac_value.funcs.encode = enc_mac;
		}
		return true;
	case P_MIN:
		onrp_mac_cfg_range_pb(&mac, NULL);
		msg.mac_min.funcs.encode = enc_mac;
		return true;
	case P_MAX:
		onrp_mac_cfg_range_pb(NULL, &mac);
		msg.mac_max.funcs.encode = enc_mac;
		return true;
	default:
		if (!onrp_mac_cfg_coded_pb(i - P_CODED, &coded)) {
			return false;
		}
		msg.mac_coded.funcs.encode = enc_coded;
		return true;
	}
}

static size_t piece_size(unsigned int i)
{
	size_t n = SIZE_MAX;

	return piece(i) && pb_get_encoded_size(&n, onrp_settings_Settings_fields, &msg) ? n
										      : SIZE_MAX;
}

void gw_settings_announce(void)
{
	unsigned int first[PARTS_MAX + 1U], parts = 0, n = 0;
	size_t used = 0;

	k_mutex_lock(&lock, K_FOREVER);
	have_value = gw_mac_cfg_get(&value);
	/* The parts: as many pieces as fit each. */
	for (size_t sz; (sz = piece_size(n)) != SIZE_MAX; n++) {
		if (sz > sizeof(buf)) {
			LOG_ERR("settings: piece %u (%u octets) fits no part — not sent", n,
				(unsigned int)sz);
			goto out;
		}
		if (parts == 0U || used + sz > sizeof(buf)) {
			if (parts == PARTS_MAX) {
				LOG_ERR("settings: more than %u parts — not sent", PARTS_MAX);
				goto out;
			}
			first[parts++] = n;
			used = 0;
		}
		used += sz;
	}
	first[parts] = n;
	for (unsigned int p = 0; p < parts; p++) {
		pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
		bool ok = true;

		for (unsigned int i = first[p]; ok && i < first[p + 1U]; i++) {
			ok = piece(i) && pb_encode(&out, onrp_settings_Settings_fields, &msg);
		}
		if (!ok || link_settings_send((uint8_t)p, (uint8_t)parts, buf, out.bytes_written) != 0) {
			LOG_WRN("settings: part %u of %u not sent", p, parts);
		}
	}
	LOG_DBG("settings: %u piece(s) in %u part(s)", n, parts);
out:
	k_mutex_unlock(&lock);
}

void gw_settings_init(void)
{
	link_settings_set(gw_settings_announce);
}
