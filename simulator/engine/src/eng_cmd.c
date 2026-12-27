// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The engine's commands (sim_engine.h lists them): one text line each. */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/util.h>

#include "eng_priv.h"
#include "sim_engine.h"

#define ARGS        9
#define HEX_MAX     70 /* octets of `send … 0x…`: a command line holds 160 characters */
#define POS_MAX_MM  1000000000 /* a position: at most 1000 km from the origin */
#define JAM_MAX_DBM 200 /* an interferer's level: within 200 dBm of 0, beyond any radio's */

static bool ready;
static uint8_t octets[HEX_MAX];

static int fail(int err, const char *why)
{
	out("{\"ev\":\"err\",\"t\":%u,\"s\":%s}", eng_ms(), out_q(why));
	return err;
}

/* Metres with decimals to mm, without floating point (the same digits on
 * every machine). Farther than 1000 km from the origin counts as 1000 km:
 * out of every radio's reach either way, and no number here or in the
 * distances of the world leaves its type. */
static int32_t mm(const char *s)
{
	bool neg = *s == '-';
	int64_t v = 0;
	int32_t frac = 0, scale = 100;

	for (s += neg; *s >= '0' && *s <= '9'; s++) {
		v = ONRP_MIN(v * 10 + (*s - '0'), POS_MAX_MM);
	}
	if (*s == '.') {
		for (s++; *s >= '0' && *s <= '9' && scale > 0; s++, scale /= 10) {
			frac += (*s - '0') * scale;
		}
	}
	v = ONRP_MIN(v * 1000 + frac, POS_MAX_MM);
	return (int32_t)(neg ? -v : v);
}

/* Octets in hex (two digits each) into out: how many, -EINVAL. */
static int hex(const char *s, uint8_t *out)
{
	int n = 0;

	for (; s[0] != '\0' && s[1] != '\0' && n < HEX_MAX; s += 2) {
		char d[3] = {s[0], s[1], '\0'};
		char *end;
		unsigned long v = strtoul(d, &end, 16);

		if (*end != '\0') {
			return -EINVAL;
		}
		out[n++] = (uint8_t)v;
	}
	return *s == '\0' && n > 0 ? n : -EINVAL;
}

static int on_off(const char *s)
{
	return strcmp(s, "on") == 0 ? 1 : strcmp(s, "off") == 0 ? 0 : -1;
}

static int run(int argc, char **a)
{
	struct eng_node *nd = argc > 1 ? net_find(a[1]) : NULL;
	const char *why;
	char text[200];
	int v;

	if (strcmp(a[0], "reset") == 0) {
		net_reset(argc > 1 ? strtoull(a[1], NULL, 0) : 1U,
			  argc > 2 ? (unsigned int)strtoul(a[2], NULL, 0) : 0U,
			  argc > 3 ? (unsigned int)strtoul(a[3], NULL, 0) : 0U);
		return 0;
	}
	if (strcmp(a[0], "world") == 0) {
		v = net_world(argc > 1 ? strtoull(a[1], NULL, 0) : 1U,
			      argc > 2 ? (unsigned int)strtoul(a[2], NULL, 0) : 0U,
			      argc > 3 ? (unsigned int)strtoul(a[3], NULL, 0) : 0U);
		return v ? fail(v, "world: before the first node") : 0;
	}
	if (strncmp(a[0], "CONFIG_", 7) == 0) {
		v = conf_line(a[0]);
		return v ? fail(v, "a settings-file line the simulator cannot take: a setting "
				   "the stack does not have, a value out of its range, or MCS / "
				   "part / door after the first node") : 0;
	}
	if (strcmp(a[0], "kind") == 0 && argc >= 2) {
		v = conf_kind(argc, a);
		return v ? fail(v, "kind <name> [link=listen|slot|sleep] [size=bytes] [every=s] "
				   "[qos=0|1] [down=s] [down_size=bytes]; 8 kinds, 1500 bytes") : 0;
	}
	if (strcmp(a[0], "set") == 0 && argc >= 3) {
		v = conf_set(a[1], a[2]);
		return v ? fail(v, "set: no such setting, a value out of its range, or mcs / part "
				   "/ door after the first node") : 0;
	}
	if (strcmp(a[0], "power") == 0) {
		v = conf_power(argc, a);
		return v ? fail(v, "power [tx_ma=] [rx_ma=] [floor_on_ua=] [floor_off_ua=] "
				   "[wake_ms=] [wake_ma=] [battery_mah=]") : 0;
	}
	if (strcmp(a[0], "node") == 0 && argc >= 4) {
		bool sink = argc > 4 && strcmp(a[4], "sink") == 0;
		bool app = argc > 4 && strcmp(a[4], "app") == 0;
		int kind = argc > 4 && !sink && !app ? conf_kind_find(a[4]) : 0;

		if (kind < 0) {
			return fail(-ENOENT, "node: no kind of that name (define it with `kind`)");
		}
		/* Asked before the world counts the node: it cannot take one
		 * back, and every later `node` would fail for that. */
		why = conf_refused();
		if (why != NULL) {
			(void)snprintf(text, sizeof(text), "node: the stack does not take the "
				       "settings (%s); change them with `set`", why);
			return fail(-EDOM, text);
		}
		v = net_add(a[1], mm(a[2]), mm(a[3]), sink, kind, app);
		return v == -ENOENT ? fail(v, "node … app: no app given (onrp-sim --app <library>)")
		       : v == -EIO || v == -EPROTO
			   ? fail(v, "node … app: the app's library did not load, or is not one of "
				     "simulator/app/ (make sim builds it)")
		       : v == -ESTALE
			   ? fail(v, "node: a node before this one failed half-way; `reset` and "
				     "set the world up again")
		       : v ? fail(v, "node: a new name, at most 11 characters; one sink; 64 nodes")
			   : 0;
	}
	if (strcmp(a[0], "mark") == 0) {
		meas_mark();
		return 0;
	}
	if (strcmp(a[0], "report") == 0) {
		report_all();
		return 0;
	}
	if (strcmp(a[0], "expect") == 0) {
		v = report_expect(argc, a);
		return v == -EINVAL ? fail(v, "expect <delivered_pm|lat_p95|lat_max|linked|unlinked|"
					      "up_s|lost|problems|hints|routers|deepest> <>=|<=|==> "
					      "<number>") : v;
	}
	if (strcmp(a[0], "jam") == 0 && argc >= 3) {
		const long dbm = strtol(a[2], NULL, 0);
		const struct onrp_sim_interferer j = {
			.carrier = (uint16_t)strtoul(a[1], NULL, 0),
			.power_q1 = (int16_t)(2 * ONRP_CLAMP(dbm, -JAM_MAX_DBM, JAM_MAX_DBM)),
		};

		v = onrp_sim_interferer_add(&eng.w, &j);
		return v < 0 ? fail(v, "jam <channel> <dBm at every node>: at most 16") : 0;
	}
	if (strcmp(a[0], "unjam") == 0) {
		onrp_sim_interferers_clear(&eng.w);
		return 0;
	}
	if (strcmp(a[0], "app") == 0 && argc >= 2) {
		v = app_load(a[1]);
		return v ? fail(v, "app <library>: the command line only, a library to read") : 0;
	}
	if (strcmp(a[0], "start") == 0) {
		return net_start();
	}
	if (strcmp(a[0], "run") == 0 && argc >= 2) {
		net_run((uint32_t)strtoul(a[1], NULL, 0));
		return 0;
	}
	if (strcmp(a[0], "state") == 0) {
		net_state();
		return 0;
	}
	if (strcmp(a[0], "pace") == 0 && argc >= 2 && strtoul(a[1], NULL, 0) > 0) {
		/* The built-in kinds' report period. */
		eng.kind[0].every_ms = eng.kind[1].every_ms = (uint32_t)strtoul(a[1], NULL, 0) * 1000U;
		return 0;
	}
	if ((strcmp(a[0], "radio") == 0 || strcmp(a[0], "log") == 0) && argc >= 2 &&
	    (v = on_off(a[1])) >= 0) {
		*(a[0][0] == 'r' ? &eng.radio : &eng.log) = v != 0;
		return 0;
	}
	if (argc >= 2 && nd == NULL) {
		return fail(-ENOENT, "no node of that name");
	}
	if (strcmp(a[0], "status") == 0) {
		net_status(nd);
		return 0;
	}
	if ((strcmp(a[0], "on") == 0 || strcmp(a[0], "off") == 0) && argc >= 2) {
		return net_power(nd, a[0][1] == 'n');
	}
	if (strcmp(a[0], "move") == 0 && argc >= 4) {
		return net_move(nd, mm(a[2]), mm(a[3]));
	}
	if (strcmp(a[0], "sleepy") == 0 && argc >= 3 && (v = on_off(a[2])) >= 0) {
		return net_sleepy(nd, v != 0);
	}
	if (strcmp(a[0], "send") == 0 && argc >= 4) {
		const bool back = strcmp(a[2], "backend") == 0, all = strcmp(a[2], "all") == 0;
		const struct eng_node *to = back || all ? NULL : net_find(a[2]);
		bool q1 = argc > 4 && strcmp(a[4], "q1") == 0;
		int len = strncmp(a[3], "0x", 2) == 0 ? hex(&a[3][2], octets) : 0;
		uint32_t id = back ? ONRP_NODE_BACKEND : all ? ONRP_NODE_BROADCAST : 0U;

		if (to == NULL && id == 0U) {
			return fail(-ENOENT, "send: no node of that name to send to");
		}
		id = to != NULL ? to->long_id : id;
		v = len < 0 ? len
		    : len > 0 ? net_send(nd, id, (size_t)len, q1, octets)
			      : net_send(nd, id, strtoul(a[3], NULL, 0), q1, NULL);
		return v ? fail(v, "send: a node to backend, another node or all, the sink to a "
				   "node or all; up to 1500 bytes (a node to a node 1488, to all "
				   "200; in hex: up to 70), to all without q1, while it has a way "
				   "there and a free buffer") : 0;
	}
	if (strcmp(a[0], "gpio") == 0 && argc >= 4) {
		v = app_input(nd, a[2], (int)strtol(a[3], NULL, 0));
		return v ? fail(v, "gpio <node> <pin> 0|1: a node that runs the app, a pin it "
				   "named") : 0;
	}
	return fail(-EINVAL, "unknown command or too few words");
}

static void ready_once(void)
{
	if (!ready) {
		ready = true;
		out_reset();
		net_reset(1, 0, 0);
	}
}

int eng_app(const char *path)
{
	int v;

	ready_once();
	v = app_load(path);
	return v ? fail(v, "the app: the command line only, a library to read") : 0;
}

int eng_exec(const char *line)
{
	char copy[160];
	char *a[ARGS];
	int argc = 0;

	ready_once();
	strncpy(copy, line, sizeof(copy) - 1U);
	copy[sizeof(copy) - 1U] = '\0';
	for (char *t = strtok(copy, " \t\r\n"); t != NULL && argc < ARGS; t = strtok(NULL, " \t\r\n")) {
		a[argc++] = t;
	}
	if (argc == 0 || a[0][0] == '#') {
		return 0;
	}
	return run(argc, a);
}
