// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The MAC configuration as protobuf (<onrp/mac/config_pb.h>, rule C2):
 * the whole configuration and back, only what changed, a
 * value out of its range, an airtime setting by profile number (another
 * firmware's skipped), the safe ranges and the coded values; a whole
 * configuration told from a part of one.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/sys/util.h>
#include <zephyr/ztest.h>

#include <pb_common.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/config_pb.h>

#include "scenario.h"

static uint8_t buf[512];

ZTEST(cfg_pb, test_round_trip)
{
	struct onrp_mac_cfg a, b;
	onrp_cfg_MacConfig m;
	int n;

	onrp_mac_cfg_defaults(&a);
	a.version = 7;
	a.beacon.cluster_period_ms = 500;
	a.radio.tx_power_dbm = 10;
	a.mesh.cost = ONRP_MAC_COST_HOPS;
	onrp_mac_cfg_to_pb(&a, &m);
	n = onrp_mac_cfg_pb_encode(&m, buf, sizeof(buf));
	zassert_true(n > 0, "%d", n);
	zassert_ok(onrp_mac_cfg_pb_decode(buf, (size_t)n, &m));
	zassert_equal(m.airtime_count, 8, "default and battery 3 fields, router and spare 1");
	memset(&b, 0, sizeof(b));
	zassert_ok(onrp_mac_cfg_from_pb(&b, &m));
	onrp_mac_cfg_diff_pb(&b, &a, &m);
	zassert_equal(onrp_mac_cfg_pb_encode(&m, buf, sizeof(buf)), 0, "the whole configuration back");
}

ZTEST(cfg_pb, test_only_what_changed)
{
	struct onrp_mac_cfg base, c;
	onrp_cfg_MacConfig m;
	int n;

	onrp_mac_cfg_defaults(&base);
	c = base;
	c.beacon.cluster_period_ms = 500;
	c.keepalive.forget_after = 9;
	zassert_ok(onrp_mac_cfg_key_set(&c, "airtime.battery.repetition", 50));
	onrp_mac_cfg_diff_pb(&c, &base, &m);
	zassert_true(m.has_beacon && m.beacon.has_cluster_period_ms);
	zassert_false(m.beacon.has_network_period_ms);
	zassert_false(m.has_rach || m.has_mesh || m.has_join || m.has_version);
	zassert_equal(m.airtime_count, 1);
	zassert_equal(m.airtime[0].profile, test_battery.id);
	zassert_equal(m.airtime[0].field, onrp_cfg_AirtimeField_AIRTIME_REPETITION);
	n = onrp_mac_cfg_pb_encode(&m, buf, sizeof(buf));
	zassert_true(n > 0 && n < 24, "three settings in %d octets", n);
	/* Onto the build's: the same configuration. */
	struct onrp_mac_cfg d = base;

	zassert_ok(onrp_mac_cfg_from_pb(&d, &m));
	zassert_mem_equal(&d, &c, sizeof(c));
}

ZTEST(cfg_pb, test_refused)
{
	struct onrp_mac_cfg c, before;
	onrp_cfg_MacConfig m = onrp_cfg_MacConfig_init_zero;

	onrp_mac_cfg_defaults(&c);
	before = c;
	m.has_assoc = true;
	m.assoc.has_max_children = true;
	m.assoc.max_children = 300; /* a uint8_t */
	zassert_equal(onrp_mac_cfg_from_pb(&c, &m), -ERANGE);
	zassert_mem_equal(&c, &before, sizeof(c), "unchanged");
	m = (onrp_cfg_MacConfig)onrp_cfg_MacConfig_init_zero;
	m.airtime_count = 2;
	m.airtime[0] = (onrp_cfg_Airtime){.profile = 99,
					  .field = onrp_cfg_AirtimeField_AIRTIME_REPETITION,
					  .value = 5};
	m.airtime[1] = (onrp_cfg_Airtime){.profile = test_battery.id,
					  .field = onrp_cfg_AirtimeField_AIRTIME_LISTEN_EVERY,
					  .value = 7};
	zassert_equal(onrp_mac_cfg_from_pb(&c, &m), 1, "another firmware's profile skipped");
	zassert_equal(c.airtime.n, 1, "the rest taken");
	before = c;
	m.airtime[1].value = 300;
	zassert_equal(onrp_mac_cfg_from_pb(&c, &m), -ERANGE, "listen_every is 1..255");
	zassert_mem_equal(&c, &before, sizeof(c), "unchanged");
	zassert_equal(onrp_mac_cfg_pb_decode((const uint8_t *)"\x12\xff", 2, &m), -EBADMSG);
}

/* An earlier version's hop limit in field 10 (1 to 15) means on. */
ZTEST(cfg_pb, test_hop_limit_is_on)
{
	struct onrp_mac_cfg c;
	onrp_cfg_MacConfig m = onrp_cfg_MacConfig_init_zero;

	onrp_mac_cfg_defaults(&c);
	m.has_mesh = true;
	m.mesh.has_source_routing = true;
	m.mesh.source_routing = 15;
	zassert_ok(onrp_mac_cfg_from_pb(&c, &m));
	zassert_equal(c.mesh.source_routing, 1);
	zassert_ok(onrp_mac_cfg_validate(&c, NULL));
	m.mesh.source_routing = 0;
	zassert_ok(onrp_mac_cfg_from_pb(&c, &m));
	zassert_equal(c.mesh.source_routing, 0, "off stays off");
}

ZTEST(cfg_pb, test_ranges)
{
	onrp_cfg_MacConfig lo, hi;
	int n;

	onrp_mac_cfg_range_pb(&lo, &hi);
	zassert_equal(lo.rach.every_frames, 3, "1 and 2 leave no frame beside the door's");
	zassert_equal(hi.rach.every_frames, 255);
	zassert_equal(lo.radio.tx_power_dbm, 0);
	zassert_equal(hi.radio.tx_power_dbm, 23);
	/* The shortest beacon periods taken, not the code tables' shortest. */
	zassert_equal(lo.beacon.cluster_period_ms, 50);
	zassert_equal(hi.beacon.cluster_period_ms, 32000);
	zassert_equal(lo.beacon.network_period_ms, 100);
	zassert_equal(hi.beacon.network_period_ms, 4000);
	zassert_equal(lo.mesh.cost, onrp_cfg_Cost_COST_QUALITY);
	zassert_equal(hi.mesh.cost, onrp_cfg_Cost_COST_HOPS);
	zassert_false(lo.has_version || hi.has_version, "no setting");
	zassert_equal(lo.airtime_count, 8);
	zassert_equal(hi.airtime_count, 8);
	zassert_equal(hi.airtime[0].value, 255, "repetition up to 255");
	/* The largest valid configuration: every field at its highest, as
	 * many airtime entries as a configuration holds, a version of 32 bits. */
	hi.has_version = true;
	hi.version = UINT32_MAX;
	while (hi.airtime_count < ONRP_MAC_AIRTIME_KV_MAX) {
		hi.airtime[hi.airtime_count++] = (onrp_cfg_Airtime){
			.profile = 255, .field = onrp_cfg_AirtimeField_AIRTIME_REPETITION, .value = 255};
	}
	n = onrp_mac_cfg_pb_encode(&hi, buf, sizeof(buf));
	printk("the largest valid MacConfig: %d octets\n", n);
	zassert_true(n > 0 && n <= ONRP_MAC_CFG_PB_MAX, "%d", n);
}

static int32_t val(const pb_field_iter_t *it)
{
	int32_t v = 0;

	memcpy(&v, it->pData, MIN(it->data_size, sizeof(v)));
	return v;
}

static bool has(const pb_field_iter_t *it)
{
	return *(const bool *)it->pSize;
}

/* Every field of every group has a safe range, and the build's value lies
 * in it (what the gateway reports). */
ZTEST(cfg_pb, test_every_field_ranged)
{
	static onrp_cfg_MacConfig d, lo, hi;
	struct onrp_mac_cfg c;
	pb_field_iter_t a, b, h;
	unsigned int n = 0;

	onrp_mac_cfg_defaults(&c);
	onrp_mac_cfg_to_pb(&c, &d);
	onrp_mac_cfg_range_pb(&lo, &hi);
	zassert_true(pb_field_iter_begin(&a, onrp_cfg_MacConfig_fields, &d) &&
		     pb_field_iter_begin(&b, onrp_cfg_MacConfig_fields, &lo) &&
		     pb_field_iter_begin(&h, onrp_cfg_MacConfig_fields, &hi));
	do {
		pb_field_iter_t x, y, z;

		if (PB_LTYPE(a.type) != PB_LTYPE_SUBMESSAGE || PB_HTYPE(a.type) == PB_HTYPE_REPEATED) {
			continue; /* version, airtime */
		}
		zassert_true(has(&a) && has(&b) && has(&h), "group %u", a.tag);
		zassert_true(pb_field_iter_begin(&x, a.submsg_desc, a.pData) &&
			     pb_field_iter_begin(&y, b.submsg_desc, b.pData) &&
			     pb_field_iter_begin(&z, h.submsg_desc, h.pData));
		do {
			zassert_true(has(&x) && has(&y) && has(&z), "%u.%u", a.tag, x.tag);
			zassert_true(val(&y) <= val(&x) && val(&x) <= val(&z) && val(&z) > 0,
				     "%u.%u = %d out of %d..%d", a.tag, x.tag, val(&x), val(&y),
				     val(&z));
			n++;
		} while (pb_field_iter_next(&x) && pb_field_iter_next(&y) && pb_field_iter_next(&z));
	} while (pb_field_iter_next(&a) && pb_field_iter_next(&b) && pb_field_iter_next(&h));
	zassert_equal(n, 43, "every field of MacConfig: %u", n);
}

/* A whole configuration — what the gateway radio takes from its host
 * (`!C`) — has its version and every field; without any one of them, or
 * with only what a network changed, it is a part. */
ZTEST(cfg_pb, test_complete)
{
	static onrp_cfg_MacConfig m;
	struct onrp_mac_cfg c, base;
	pb_field_iter_t g, f;
	unsigned int n = 0;

	onrp_mac_cfg_defaults(&c);
	onrp_mac_cfg_to_pb(&c, &m);
	zassert_true(onrp_mac_cfg_pb_complete(&m));
	m.airtime_count = 0;
	zassert_true(onrp_mac_cfg_pb_complete(&m), "the airtime entries do not count");
	zassert_true(pb_field_iter_begin(&g, onrp_cfg_MacConfig_fields, &m));
	do {
		if (PB_HTYPE(g.type) == PB_HTYPE_REPEATED) {
			continue; /* airtime */
		}
		*(bool *)g.pSize = false; /* the version, or a whole group */
		zassert_false(onrp_mac_cfg_pb_complete(&m), "without %u", g.tag);
		*(bool *)g.pSize = true;
		if (PB_LTYPE(g.type) != PB_LTYPE_SUBMESSAGE) {
			continue;
		}
		zassert_true(pb_field_iter_begin(&f, g.submsg_desc, g.pData));
		do {
			*(bool *)f.pSize = false;
			zassert_false(onrp_mac_cfg_pb_complete(&m), "without %u.%u", g.tag, f.tag);
			*(bool *)f.pSize = true;
			n++;
		} while (pb_field_iter_next(&f));
	} while (pb_field_iter_next(&g));
	zassert_equal(n, 43, "every field of MacConfig: %u", n);
	zassert_true(onrp_mac_cfg_pb_complete(&m), "all back");

	base = c;
	c.version = 3;
	c.beacon.cluster_period_ms = 500;
	onrp_mac_cfg_diff_pb(&c, &base, &m);
	zassert_false(onrp_mac_cfg_pb_complete(&m), "what a network changed");
	zassert_false(onrp_mac_cfg_pb_complete(NULL));
}

/* A sender built before a setting existed does not send it: the receiver
 * hears which one, and runs on the value its own build has for it. (The
 * gateway's radio refused such a configuration and kept its MAC down
 * until its host was updated too.) */
ZTEST(cfg_pb, test_a_setting_the_sender_lacks)
{
	static onrp_cfg_MacConfig m;
	struct onrp_mac_cfg sent, got;
	const char *first = "x", *why = NULL;

	onrp_mac_cfg_defaults(&sent);
	sent.version = 7;
	sent.beacon.cluster_period_ms = 500;
	sent.beacon.network_channel = 1663;
	onrp_mac_cfg_to_pb(&sent, &m);
	zassert_equal(onrp_mac_cfg_pb_absent(&m, &first), 0);
	zassert_is_null(first);

	m.beacon.has_network_channel = false;
	m.loss.has_max_missed = false;
	zassert_equal(onrp_mac_cfg_pb_absent(&m, &first), 2);
	zassert_str_equal(first, "beacon.network_channel");
	zassert_equal(onrp_mac_cfg_pb_absent(&m, NULL), 2);
	zassert_false(onrp_mac_cfg_pb_complete(&m));

	onrp_mac_cfg_defaults(&got);
	zassert_equal(onrp_mac_cfg_from_pb(&got, &m), 0);
	zassert_equal(got.version, 7);
	zassert_equal(got.beacon.cluster_period_ms, 500, "what it sent");
	zassert_equal(got.beacon.network_channel, CONFIG_ONRP_CFG_BEACON_NETWORK_CHANNEL,
		      "what it lacks: the build's");
	zassert_equal(got.loss.max_missed, CONFIG_ONRP_CFG_LOSS_MAX_MISSED);
	zassert_ok(onrp_mac_cfg_validate(&got, &why), "%s", why != NULL ? why : "");
}

ZTEST(cfg_pb, test_coded)
{
	onrp_cfg_Coded k;
	unsigned int n = 0;

	static onrp_cfg_MacConfig d;
	struct onrp_mac_cfg c;

	zassert_true(onrp_mac_cfg_coded_pb(0, &k));
	zassert_equal(k.group, onrp_cfg_MacConfig_beacon_tag);
	zassert_equal(k.field, onrp_cfg_Beacon_cluster_period_ms_tag);
	/* What the check refuses is not offered: Table 6.4.2.2-1 without
	 * its 10 ms, and for the Network Beacon without its 50 ms. */
	zassert_equal(k.values_count, 10);
	zassert_equal(k.values[0], 50);
	zassert_true(onrp_mac_cfg_coded_pb(1, &k));
	zassert_equal(k.field, onrp_cfg_Beacon_network_period_ms_tag);
	zassert_equal(k.values_count, 6);
	zassert_equal(k.values[0], 100);
	onrp_mac_cfg_defaults(&c);
	onrp_mac_cfg_to_pb(&c, &d);
	/* The build's value of each is one of its codes. */
	while (onrp_mac_cfg_coded_pb(n, &k)) {
		pb_field_iter_t g, f;
		bool found = false;

		zassert_true(pb_field_iter_begin(&g, onrp_cfg_MacConfig_fields, &d) &&
			     pb_field_iter_find(&g, k.group));
		zassert_true(pb_field_iter_begin(&f, g.submsg_desc, g.pData) &&
			     pb_field_iter_find(&f, k.field));
		for (pb_size_t i = 0; i < k.values_count; i++) {
			found = found || k.values[i] == val(&f);
		}
		zassert_true(found, "%u.%u = %d", k.group, k.field, val(&f));
		n++;
	}
	zassert_equal(n, 8);
}

static void *setup(void)
{
	onrp_airtime_profiles_reset();
	test_airtime_app();
	return NULL;
}

ZTEST_SUITE(cfg_pb, NULL, setup, NULL, NULL, NULL);
