// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The developer's app on a node (the command line; doc/simulator/
 * engine.org, "Your own app"): its library built for the PC
 * (simulator/app/), one copy loaded per node — a file loaded once more is
 * the same copy, so each node's is a file of its own for that moment —
 * and that copy's host: the clock, its wake-ups, its log and pins as
 * events, its node on the device's simulated radio.
 */

#define _DEFAULT_SOURCE /* realpath() */
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/node_join.h>

#include "eng_app.h"

struct app_node app_nodes[ENG_NODES];
static char lib_path[400];

/* Its full path: dlopen() looks for a bare name elsewhere. */
int app_load(const char *path)
{
	char *full = realpath(path, NULL);

	if (full == NULL || strlen(full) >= sizeof(lib_path)) {
		free(full);
		return -ENOENT;
	}
	strcpy(lib_path, full);
	free(full);
	return 0;
}

static int copy_file(const char *from, const char *to)
{
	static char chunk[65536];
	FILE *in = fopen(from, "rb"), *out = in != NULL ? fopen(to, "wb") : NULL;
	size_t n;
	int err = in != NULL && out != NULL ? 0 : -EIO;

	while (err == 0 && (n = fread(chunk, 1, sizeof(chunk), in)) > 0) {
		err = fwrite(chunk, 1, n, out) == n ? 0 : -EIO;
	}
	if (in != NULL) {
		fclose(in);
	}
	if (out != NULL && fclose(out) != 0) {
		err = -EIO;
	}
	return err;
}

/* ---- The host of a copy ------------------------------------------------------ */

static uint64_t h_now(void *ctx)
{
	(void)ctx;
	return onrp_sim_now(&eng.w) / ONRP_PHY_TICKS_PER_MS;
}

static void h_wake_at(void *ctx, uint64_t ms)
{
	const struct eng_node *nd = ctx;

	onrp_sim_wake_at(&eng.w, nd->ix, ONRP_PHY_MS_TO_TICKS(ms));
}

static void h_log(void *ctx, int level, const char *module, const char *text)
{
	static const char *const lvl[] = {"none", "err", "wrn", "inf", "dbg"};
	const struct eng_node *nd = ctx;

	out("{\"ev\":\"app\",\"t\":%u,\"node\":%s,\"lvl\":\"%s\",\"mod\":%s,\"s\":%s}", eng_ms(),
	    out_q(nd->name), lvl[level >= 0 && level <= 4 ? level : 0], out_q(module), out_q(text));
}

static void h_gpio(void *ctx, const char *pin, int value)
{
	const struct eng_node *nd = ctx;

	out("{\"ev\":\"gpio\",\"t\":%u,\"node\":%s,\"pin\":%s,\"v\":%d}", eng_ms(), out_q(nd->name),
	    out_q(pin), value);
}

static int h_node_init(void *ctx, struct onrp_node *n, const struct onrp_node_cfg *cfg)
{
	struct eng_node *nd = ctx;
	struct app_node *an = &app_nodes[nd->ix];
	struct onrp_node_cfg c = *cfg;

	/* The network's: its identity and settings; the rest the app's. */
	c.long_id = nd->long_id;
	c.network_id = 0;
	c.channel = 0;
	c.settings = &an->settings;
	app_chain(an, cfg->hooks, cfg->user);
	c.hooks = &an->chain;
	c.user = nd;
	nd->sleepy = cfg->power_constrained;
	return net_attach(nd, n, &c);
}

static void h_join_info(void *ctx, struct onrp_node_join_info *ji)
{
	const struct eng_node *nd = ctx;

	ji->joined = true;
	ji->network_id = ENG_NET_ID;
	ji->long_rd_id = nd->long_id;
}

/* ---- Copies ------------------------------------------------------------------ */

int app_add(struct eng_node *nd)
{
	struct app_node *an = &app_nodes[nd->ix];
	char copy[sizeof(lib_path) + 16];
	void *lib;

	if (lib_path[0] == '\0') {
		return -ENOENT;
	}
	(void)snprintf(copy, sizeof(copy), "%s.%d", lib_path, nd->ix);
	if (copy_file(lib_path, copy) != 0) {
		return -EIO;
	}
	lib = dlopen(copy, RTLD_NOW | RTLD_LOCAL);
	(void)remove(copy); /* loaded: the file is no longer needed */
	if (lib == NULL) {
		out("{\"ev\":\"err\",\"t\":%u,\"s\":%s}", eng_ms(), out_q(dlerror()));
		return -EIO;
	}
	memset(an, 0, sizeof(*an));
	an->lib = lib;
	an->a = dlsym(lib, "onrp_sim_app");
	if (an->a == NULL || an->a->version != ONRP_SIM_APP_VERSION) {
		dlclose(lib);
		memset(an, 0, sizeof(*an));
		return -EPROTO; /* not built with simulator/app/ of this engine */
	}
	an->settings = eng.cfg;
	an->host = (struct onrp_sim_app_host){
		.ctx = nd,
		.now_ms = h_now,
		.wake_at = h_wake_at,
		.log = h_log,
		.gpio = h_gpio,
		.node_init = h_node_init,
		.join_info = h_join_info,
	};
	an->a->attach(&an->host);
	return 0;
}

int app_power(struct eng_node *nd, bool on)
{
	const struct app_node *an = &app_nodes[nd->ix];
	int err;

	if (!on) {
		an->a->off();
		return 0;
	}
	err = an->a->main();
	if (err != 0) {
		out("{\"ev\":\"err\",\"t\":%u,\"s\":\"%s: the app's main() returned %d\"}", eng_ms(),
		    nd->name, err);
	}
	return err;
}

int app_input(struct eng_node *nd, const char *pin, int value)
{
	const struct app_node *an = &app_nodes[nd->ix];

	if (!nd->app || !nd->on) {
		return -EINVAL;
	}
	return an->a->input(pin, value);
}

void app_reset(void)
{
	for (int i = 0; i < ENG_NODES; i++) {
		if (app_nodes[i].lib != NULL) {
			dlclose(app_nodes[i].lib);
		}
	}
	memset(app_nodes, 0, sizeof(app_nodes));
}
