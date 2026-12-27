// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the network's settings as they travel (MacConfig of
 * proto/mac-config_001.proto; src/mac/config/cfg_pb.c with nanopb): the
 * input is the item of the configuration data a node gets from its
 * parent. What must hold: settings that are refused leave the node's as
 * they were; settings that are taken and are valid derive the MAC's
 * parameters, encode within ONRP_MAC_CFG_PB_MAX, and what was encoded
 * gives the same settings again.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/config_pb.h>

#include "fuzz_common.h"

/* c as the octets that travel (every field): its length. */
static int octets(const struct onrp_mac_cfg *c, uint8_t *out, size_t cap)
{
	static onrp_cfg_MacConfig m;

	onrp_mac_cfg_to_pb(c, &m);
	return onrp_mac_cfg_pb_encode(&m, out, cap);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static uint8_t one[2U * ONRP_MAC_CFG_PB_MAX], two[2U * ONRP_MAC_CFG_PB_MAX];
	static onrp_cfg_MacConfig m, m2;
	static struct onrp_mac_cfg c, was, c2;
	struct onrp_mac_params par;
	const char *why = NULL;
	int r, n, k;

	if (size > 1024U) {
		return -1;
	}
	r = onrp_mac_cfg_pb_decode(data, size, &m);
	FUZZ_CHECK(r == 0 || r == -EBADMSG, "decode: %d", r);
	if (r != 0) {
		return 0;
	}
	FUZZ_CHECK(m.airtime_count <= sizeof(m.airtime) / sizeof(m.airtime[0]), "%u airtime entries",
		   (unsigned int)m.airtime_count);
	(void)onrp_mac_cfg_pb_absent(&m, &why);
	(void)onrp_mac_cfg_pb_complete(&m);
	onrp_mac_cfg_defaults(&c);
	was = c;
	r = onrp_mac_cfg_from_pb(&c, &m);
	if (r < 0) {
		FUZZ_CHECK(r == -ERANGE || r == -ENOSPC, "from the message: %d", r);
		FUZZ_CHECK(memcmp(&c, &was, sizeof(c)) == 0, "refused settings changed the node's");
		return 0;
	}
	FUZZ_CHECK(c.airtime.n <= ONRP_MAC_AIRTIME_KV_MAX, "%u airtime fields set", c.airtime.n);
	why = NULL;
	if (onrp_mac_cfg_validate(&c, &why) != 0) {
		FUZZ_CHECK(why != NULL, "refused without a reason");
		return 0;
	}
	FUZZ_CHECK(onrp_mac_cfg_derive(&c, &par, &why) == 0, "valid settings do not derive: %s",
		   why != NULL ? why : "?");
	FUZZ_CHECK(par.cluster_period_frames != 0 && par.network_period_frames != 0, "a period of 0");
	n = octets(&c, one, sizeof(one));
	FUZZ_CHECK(n > 0 && n <= (int)ONRP_MAC_CFG_PB_MAX, "valid settings encode to %d octets", n);
	FUZZ_CHECK(onrp_mac_cfg_pb_decode(one, (size_t)n, &m2) == 0 && onrp_mac_cfg_pb_complete(&m2),
		   "the encoded settings do not decode whole");
	memset(&c2, 0, sizeof(c2));
	c2.format = c.format;
	FUZZ_CHECK(onrp_mac_cfg_from_pb(&c2, &m2) == 0, "the encoded settings are not taken");
	k = octets(&c2, two, sizeof(two));
	FUZZ_CHECK(k == n && memcmp(one, two, (size_t)n) == 0, "encoded twice: other octets");
	return 0;
}

/* A first input: settings the stack takes, so that it gets past the first
 * check — refused ones lead nowhere. */
static void seed(const char *name, const onrp_cfg_MacConfig *m)
{
	uint8_t out[ONRP_MAC_CFG_PB_MAX];
	struct onrp_mac_cfg c;
	const char *why = "they do not encode, or a value is beyond its type";
	int n = onrp_mac_cfg_pb_encode(m, out, sizeof(out));

	onrp_mac_cfg_defaults(&c);
	FUZZ_CHECK(n > 0 && onrp_mac_cfg_from_pb(&c, m) >= 0 && onrp_mac_cfg_validate(&c, &why) == 0,
		   "the settings of seed-%s are refused: %s", name, why);
	fuzz_seed(name, out, (size_t)n);
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	static onrp_cfg_MacConfig m;
	struct onrp_mac_cfg c, base;

	(void)argc;
	(void)argv;
	if (!fuzz_seeds_wanted()) {
		return 0;
	}
	onrp_mac_cfg_defaults(&c);
	onrp_mac_cfg_to_pb(&c, &m);
	seed("defaults", &m);
	base = c;
	c.version = 12;
	c.beacon.cluster_period_ms = 1000;
	c.keepalive.ul_period_s = 90;
	c.radio.tx_power_dbm = 4;
	c.mesh.cost = ONRP_MAC_COST_HOPS;
	(void)onrp_mac_cfg_key_set(&c, "airtime.default.repetition", 50);
	onrp_mac_cfg_diff_pb(&c, &base, &m);
	seed("changed", &m);
	/* The ends of the ranges. At the high one the keep-alive period is set
	 * here, to the highest of Table 6.4.3.18-1 that a node's settings hold
	 * (16 bits): what onrp_mac_cfg_range_pb() names for it is no value of
	 * the table, and the settings would be refused. */
	onrp_mac_cfg_range_pb(NULL, &m);
	m.keepalive.ul_period_s = 43200;
	seed("high", &m);
	onrp_mac_cfg_range_pb(&m, NULL);
	seed("lowest", &m);
	fuzz_seeds_done();
}
