// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a developer sets before a run: kinds of nodes with
 * their traffic, the network's settings — by key, or as the lines of a
 * firmware's settings file (firmware/conf/<name>.conf) — and what the
 * current estimate assumes. The airtime profiles are the stack's.
 */

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/mac/airtime.h>
#include <onrp/util.h>

#include "eng_priv.h"

void conf_reset(void)
{
	/* The stack's profiles and its choice by what a node says of itself,
	 * as every firmware has them (cfg_airtime_std.c): a node that may
	 * route listens always. */
	onrp_airtime_profiles_reset();
	onrp_airtime_selector_set(NULL);
	onrp_airtime_standard();
	onrp_mac_cfg_defaults(&eng.cfg);
	eng.cfg.radio.channel = 0; /* a member searches, the sink is given its channel */
	eng.fixed = (struct onrp_mac_fixed){.mcs = 3, .part_len = 4, .door = 8, .security = 1};
	/* The datasheet's currents at full power and the floors measured
	 * (doc/node/power.org): a rough estimate's start. */
	eng.power = (struct eng_power){.tx_ma = 235, .rx_ma = 47, .floor_on_ua = 2000,
				       .floor_off_ua = 2, .wake_ms = 60, .wake_ma = 37};
	memset(eng.kind, 0, sizeof(eng.kind));
	eng.kind[0] = (struct eng_kind){.used = true, .name = "node", .size = 12, .every_ms = 10000};
	eng.kind[1] = (struct eng_kind){.used = true, .sleepy = true, .link = ENG_LINK_SLEEP,
					.name = "sleepy", .size = 12, .every_ms = 10000};
}

int conf_kind_find(const char *name)
{
	for (int i = 0; i < ENG_KINDS; i++) {
		if (eng.kind[i].used && strcmp(eng.kind[i].name, name) == 0) {
			return i;
		}
	}
	return -1;
}

/* "key=value" in a: the value if the key is `key`, else NULL. */
static const char *val(const char *a, const char *key)
{
	size_t n = strlen(key);

	return strncmp(a, key, n) == 0 && a[n] == '=' ? &a[n + 1U] : NULL;
}

/* A message's size in bytes; more than a message holds: one more than
 * that, whatever the number, which conf_kind() refuses. */
static uint16_t size_val(const char *v)
{
	unsigned long n = strtoul(v, NULL, 0);

	return (uint16_t)ONRP_MIN(n, ONRP_NET_SDU_MAX + 1UL);
}

int conf_kind(int argc, char **argv)
{
	int i = conf_kind_find(argv[1]);
	struct eng_kind kind, *k = &kind;

	for (int j = 0; i < 0 && j < ENG_KINDS; j++) {
		i = eng.kind[j].used ? -1 : j;
	}
	if (i < 0 || strlen(argv[1]) >= ENG_NAME || strcmp(argv[1], "sink") == 0) {
		return -EINVAL;
	}
	/* On a copy: a line with a mistake leaves the kind as it was, and
	 * no node ever sends more than the traffic's buffer holds. */
	kind = eng.kind[i];
	if (!k->used) {
		*k = (struct eng_kind){.used = true, .size = 12, .every_ms = 10000};
		strcpy(k->name, argv[1]);
	}
	for (int a = 2; a < argc; a++) {
		const char *v;

		if ((v = val(argv[a], "size")) != NULL) {
			k->size = size_val(v);
		} else if ((v = val(argv[a], "every")) != NULL) {
			k->every_ms = (uint32_t)strtoul(v, NULL, 0) * 1000U;
		} else if ((v = val(argv[a], "qos")) != NULL) {
			k->qos = (uint8_t)(strtoul(v, NULL, 0) != 0U);
		} else if ((v = val(argv[a], "down")) != NULL) {
			k->down_ms = (uint32_t)strtoul(v, NULL, 0) * 1000U;
		} else if ((v = val(argv[a], "down_size")) != NULL) {
			k->down_size = size_val(v);
		} else if ((v = val(argv[a], "link")) != NULL) {
			k->link = strcmp(v, "slot") == 0	   ? ENG_LINK_SLOT
				  : strcmp(v, "sleep") == 0 ? ENG_LINK_SLEEP
							    : ENG_LINK_LISTEN;
			if (k->link == ENG_LINK_LISTEN && strcmp(v, "listen") != 0) {
				return -EINVAL;
			}
			k->sleepy = k->link == ENG_LINK_SLEEP;
		} else {
			return -EINVAL;
		}
	}
	if (k->size > ONRP_NET_SDU_MAX || k->down_size > ONRP_NET_SDU_MAX) {
		return -EMSGSIZE;
	}
	k->down_size = k->down_ms != 0U && k->down_size == 0U ? 12U : k->down_size;
	eng.kind[i] = kind;
	return 0;
}

int conf_set(const char *key, const char *value)
{
	int32_t v = (int32_t)strtol(value, NULL, 0);
	struct onrp_mac_fixed f = eng.fixed;
	uint8_t *fx = strcmp(key, "mcs") == 0	 ? &f.mcs
		      : strcmp(key, "part") == 0 ? &f.part_len
		      : strcmp(key, "door") == 0 ? &f.door
						 : NULL;
	const char *why;

	if (fx == NULL) {
		return onrp_mac_cfg_key_set(&eng.cfg, key, v); /* -ENOENT, -ERANGE */
	}
	if (eng.n > 0) {
		return -EBUSY; /* what a running network cannot change (C2) */
	}
	*fx = (uint8_t)v;
	if (onrp_mac_fixed_check(&f, &why) != 0) {
		return -ERANGE;
	}
	eng.fixed = f;
	return 0;
}

/* `set` checks that a value fits its field; whether the values are ones
 * the stack runs with, alone and together, it says for all of them, as
 * when a node starts. */
const char *conf_refused(void)
{
	const char *why = NULL;

	return onrp_mac_cfg_validate(&eng.cfg, &why) != 0 ? why : NULL;
}

/* A line of a settings file: the network's fixed settings and the
 * initial values of its runtime keys are taken, the rest (buffers, the
 * gateway's and the apps' part) is not the simulator's. */
int conf_line(const char *line)
{
	static const char pre[] = "CONFIG_ONRP_";
	char name[64], key[64];
	const char *eq = strchr(line, '=');
	size_t n;

	if (strncmp(line, pre, sizeof(pre) - 1U) != 0 || eq == NULL) {
		return -EINVAL;
	}
	line += sizeof(pre) - 1U;
	n = (size_t)(eq - line);
	if (n >= sizeof(name)) {
		return -EINVAL;
	}
	memcpy(name, line, n);
	name[n] = '\0';
	if (strcmp(name, "NET_MCS") == 0) {
		return conf_set("mcs", eq + 1);
	}
	if (strcmp(name, "NET_PART_LEN") == 0) {
		return conf_set("part", eq + 1);
	}
	if (strcmp(name, "NET_DOOR") == 0) {
		return conf_set("door", eq + 1);
	}
	if (strncmp(name, "CFG_", 4) == 0) {
		/* CFG_MESH_ORPHAN_HOLD_S is the key mesh.orphan_hold_s. */
		const char *k;

		for (unsigned int i = 0; (k = onrp_mac_cfg_key_name(i)) != NULL; i++) {
			size_t j = 0;

			for (; k[j] != '\0' && j < sizeof(key) - 1U; j++) {
				key[j] = k[j] == '.' ? '_' : (char)toupper((unsigned char)k[j]);
			}
			key[j] = '\0';
			if (strcmp(key, &name[4]) == 0) {
				return conf_set(k, eq + 1);
			}
		}
		/* A setting of the network's that the stack does not have: a
		 * mistyped name. (Before: skipped without a word, and the run
		 * went on with the default.) */
		return -ENOENT;
	}
	return 0; /* another part's line: the buffers, the gateway, an app */
}

int conf_power(int argc, char **argv)
{
	static const char *const keys[] = {"tx_ma", "rx_ma", "floor_on_ua", "floor_off_ua",
					   "wake_ms", "wake_ma", "battery_mah"};
	uint32_t *const field[] = {&eng.power.tx_ma, &eng.power.rx_ma, &eng.power.floor_on_ua,
				   &eng.power.floor_off_ua, &eng.power.wake_ms, &eng.power.wake_ma,
				   &eng.power.battery_mah};

	for (int a = 1; a < argc; a++) {
		const char *v = NULL;

		for (unsigned int i = 0; i < 7U && v == NULL; i++) {
			if ((v = val(argv[a], keys[i])) != NULL) {
				*field[i] = (uint32_t)strtoul(v, NULL, 0);
			}
		}
		if (v == NULL) {
			return -EINVAL;
		}
	}
	return 0;
}
