// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/net_config/net_config_cfg.c: the network's MAC configuration
 * as the host works it out (rule C2) — its starting values with the
 * cloud's stored changes on top — and the `!C` it sends its radio: every
 * field, the cloud's airtime entries as they came. The radio's side of
 * `!C` is played with the stack's own calls (onto nothing, as
 * radio/src/modules/mac/gw_mac_cfg.c does). */

#include <string.h>

#include "check.h"
#include "esp_err.h"

#include <onrp/mac/airtime.h>

#include "modules/net_config/net_config.h"
#include "modules/net_config/net_config_priv.h"

/* ---- The world around the tested file ---------------------------------- */

static net_config_mac_t stored; /* NVS: what the cloud changed */
static uint8_t sent[ONRP_MAC_CFG_PB_MAX];
static int sent_len = -1; /* the last `!C`, -1: none */

bool net_config_mac_get(net_config_mac_t *out)
{
	*out = stored;
	return stored.len > 0;
}

esp_err_t slip_bridge_send_mac_config(const uint8_t *pb, size_t len)
{
	if (len > sizeof(sent)) {
		return ESP_ERR_INVALID_SIZE;
	}
	memcpy(sent, pb, len);
	sent_len = (int)len;
	return ESP_OK;
}

/* A profile only the radio's firmware has (the stack's cfg_airtime_std.c). */
static const struct onrp_airtime_profile battery = {
	.id = 1,
	.name = "battery",
	.label = "Battery nodes",
	.link = {.repetition = 250, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 4},
	.tunable = ONRP_AIRTIME_REPETITION | ONRP_AIRTIME_LISTEN_EVERY,
};

static onrp_cfg_MacConfig m;

/* What the cloud changed, stored as it came. */
static void store(void)
{
	int n = onrp_mac_cfg_pb_encode(&m, stored.pb, sizeof(stored.pb));

	stored.version = m.version;
	stored.len = (uint16_t)(n > 0 ? n : 0);
	net_config_cfg_changed();
}

static void air(uint32_t profile, onrp_cfg_AirtimeField field, int32_t value)
{
	m.airtime[m.airtime_count++] =
		(onrp_cfg_Airtime){.profile = profile, .field = field, .value = value};
}

/* The radio with the last `!C`: complete, onto nothing, valid. The
 * airtime entries it skipped, or -1. */
static int radio_takes(struct onrp_mac_cfg *c)
{
	int skipped;

	sent_len = -1;
	net_config_cfg_push();
	if (sent_len <= 0 || onrp_mac_cfg_pb_decode(sent, (size_t)sent_len, &m) != 0 ||
	    !onrp_mac_cfg_pb_complete(&m)) {
		return -1;
	}
	memset(c, 0, sizeof(*c));
	c->format = ONRP_MAC_CFG_FORMAT;
	(void)onrp_airtime_profile_register(&battery);
	skipped = onrp_mac_cfg_from_pb(c, &m);
	onrp_airtime_profiles_reset(); /* the host has the stack's default only */
	return skipped >= 0 && onrp_mac_cfg_validate(c, NULL) == 0 ? skipped : -1;
}

/* The same settings, the airtime apart. */
static bool same(const struct onrp_mac_cfg *a, const struct onrp_mac_cfg *b)
{
	static onrp_cfg_MacConfig d;
	uint8_t buf[8];

	onrp_mac_cfg_diff_pb(a, b, &d);
	d.airtime_count = 0;
	return onrp_mac_cfg_pb_encode(&d, buf, sizeof(buf)) == 0;
}

int main(void)
{
	struct onrp_mac_cfg start, host, radio;

	onrp_mac_cfg_defaults(&start);
	CHECK(net_config_cfg_init() == ESP_OK);

	CASE("nothing from a cloud: the starting values, and the radio gets every one of them");
	net_config_cfg(&host);
	CHECK(same(&host, &start) && host.version == 0);
	CHECK(radio_takes(&radio) == 0);
	CHECK(same(&radio, &start) && radio.version == 0 && radio.airtime.n == 0);
	CHECK(m.airtime_count == 0 && sent_len <= (int)ONRP_MAC_CFG_PB_MAX);

	CASE("the cloud's changes on top, under its version; its airtime entries as they came");
	m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	m.has_version = true;
	m.version = 7;
	m.has_rach = m.rach.has_cw_max_sig = true;
	m.rach.cw_max_sig = 5;
	m.has_keepalive = m.keepalive.has_forget_after = true;
	m.keepalive.forget_after = 9;
	air(0, onrp_cfg_AirtimeField_AIRTIME_REPETITION, 50);   /* the stack's default */
	air(1, onrp_cfg_AirtimeField_AIRTIME_LISTEN_EVERY, 8);  /* the radio's battery */
	air(99, onrp_cfg_AirtimeField_AIRTIME_REPETITION, 20);  /* no firmware's */
	store();
	net_config_cfg(&host);
	CHECK(host.version == 7 && host.rach.cw_max_sig == 5 && host.keepalive.forget_after == 9);
	CHECK(host.rach.cw_min_sig == start.rach.cw_min_sig);
	CHECK(radio_takes(&radio) == 1); /* profile 99 skipped, the rest taken */
	CHECK(m.airtime_count == 3 && m.airtime[1].profile == 1 && m.airtime[1].value == 8);
	CHECK(same(&radio, &host) && radio.version == 7);
	CHECK(radio.airtime.n == 2);

	CASE("a value out of its safe range: the starting values for host and radio alike");
	m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	m.has_version = true;
	m.version = 8;
	m.has_radio = m.radio.has_tx_power_dbm = true;
	m.radio.tx_power_dbm = 30;
	air(1, onrp_cfg_AirtimeField_AIRTIME_LISTEN_EVERY, 8);
	store();
	net_config_cfg(&host);
	CHECK(same(&host, &start) && host.version == 0);
	CHECK(radio_takes(&radio) == 0);
	CHECK(same(&radio, &start) && radio.version == 0 && m.airtime_count == 0);

	CASE("changes that do not decode: the starting values");
	memset(stored.pb, 0xFF, 8);
	stored.len = 8;
	net_config_cfg_changed();
	net_config_cfg(&host);
	CHECK(same(&host, &start) && host.version == 0);
	CHECK(radio_takes(&radio) == 0 && same(&radio, &start));

	CASE("airtime entries that make the `!C` larger than a frame carries: the same");
	m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	m.has_version = true;
	m.version = 9;
	m.has_rach = m.rach.has_cw_max_sig = true;
	m.rach.cw_max_sig = 5;
	while (m.airtime_count < 22) {
		air(UINT32_MAX, onrp_cfg_AirtimeField_AIRTIME_ALWAYS_LISTEN, INT32_MIN);
	}
	store();
	CHECK(stored.len > 300);
	net_config_cfg(&host);
	CHECK(same(&host, &start) && host.version == 0);
	CHECK(radio_takes(&radio) == 0 && same(&radio, &start));

	CASE("valid ones after: taken again");
	m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	m.has_version = true;
	m.version = 10;
	m.has_harq = m.harq.has_max_retx = true;
	m.harq.max_retx = 5;
	store();
	net_config_cfg(&host);
	CHECK(host.version == 10 && host.harq.max_retx == 5);
	CHECK(radio_takes(&radio) == 0 && same(&radio, &host) && radio.version == 10);

	return t_result("t_cfg");
}
