// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` — the node on the shell (CONFIG_ONRP_NODE_SHELL): what a board on
 * the bench is asked and told, whatever app runs on it (doc/stack/mac.org,
 * "Bench setup").
 *
 *   mac, mac status        state, channel, parent, SFN, drift, association;
 *                          the data service's counters; the keys' check
 *                          values
 *   mac start | stop       onrp_node_start() / onrp_node_stop()
 *   mac children           a router's children
 *   mac release | assoc    Association Release, then stay out | associate
 *                          again (until the next start)
 *   mac move [channel]     a router's cell changes its channel without a
 *                          break; no channel: the quietest other one
 *   mac cfg                the settings by key
 *   mac set <key> <value>  change one key; applies at once if running
 *   mac keys …             node_mac_shell_keys.c
 *   mac send …, send-q1 …, send-len …, send-to …, send-to-q1 …
 *                                       node_mac_shell_send.c
 *   mac power …, route …, ignore …      node_bench.c
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/net.h>
#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "node_shell_priv.h"

/* The node's running instance (a member's PT, a sink's FT) into st;
 * a router's own cell into cell (*has_cell). */
static int status(struct onrp_mac_status *st, struct onrp_mac_status *cell, bool *has_cell,
		  struct onrp_net_stats *ns)
{
	struct onrp_node *n = node_zephyr_node();
	struct onrp_mac *m;
	int err;

	onrp_node_lock(n);
	m = onrp_node_pt(n) != NULL ? onrp_node_pt(n) : onrp_node_ft(n);
	err = onrp_mac_status_get(m, st);
	*has_cell = onrp_node_pt(n) != NULL && onrp_node_ft(n) != NULL &&
		    onrp_mac_status_get(onrp_node_ft(n), cell) == 0;
	*ns = onrp_node_net(n)->stats;
	onrp_node_unlock(n);
	return err;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	static struct onrp_mac_status st, cell; /* the shell's thread only */
	static char text[1024];
	struct onrp_net_stats ns;
	bool has_cell;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (node_zephyr_node() == NULL || status(&st, &cell, &has_cell, &ns) != 0) {
		shell_error(sh, "no node");
		return -ENODEV;
	}
	(void)onrp_mac_status_format(&st, text, sizeof(text));
	shell_print(sh, "%s", text);
	if (has_cell) {
		/* A router: its own beacons, door and children (late: what the
		 * radio could no longer make in time). */
		(void)onrp_mac_status_format(&cell, text, sizeof(text));
		shell_print(sh, "its cell: %s", text);
	}
	(void)onrp_net_stats_format(&ns, text, sizeof(text));
	shell_print(sh, "%s", text);
	(void)onrp_node_peer_format(node_zephyr_node(), text, sizeof(text));
	shell_print(sh, "%s", text);
	node_sh_keys_status(sh);
	return 0;
}

static int cmd_start(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	int err = onrp_node_start(node_zephyr_node());

	if (err == -ECANCELED) {
		shell_error(sh, "refused by the app (its before_start: the radio is in use or off)");
	} else if (err == -EALREADY) {
		shell_error(sh, "it runs already");
	} else if (err) {
		shell_error(sh, "error %d", err);
	}
	return err;
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	int err = onrp_node_stop(node_zephyr_node());

	if (err) {
		shell_error(sh, err == -EALREADY ? "stopped already" : "error %d", err);
	}
	return err;
}

/* Its broadcast window (an update's pass to several children at once) and
 * its parent's it listens in (doc/stack/mac.org "Broadcast window"). */
static int cmd_win(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_mac_win_status st;
	struct onrp_node *n = node_zephyr_node();

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (n == NULL) {
		shell_error(sh, "no node");
		return -ENODEV;
	}
	if (onrp_node_win_status(n, &st) != 0) {
		shell_error(sh, "no node");
		return -ENODEV;
	}
	if (st.open || st.closing) {
		shell_print(sh, "own window: %s, block %u (subslots %u-%u every frame), MCS%u, %u octets; "
			    "%u of %u children told, %u waiting, %u sent, %u frames skipped",
			    st.open ? "open" : "closing", st.block, st.start, st.start + st.len - 1U,
			    st.mcs, (unsigned int)st.max, st.told, st.total, st.queued,
			    (unsigned int)st.sent, (unsigned int)st.skipped);
	} else {
		shell_print(sh, "own window: closed");
	}
	if (st.listening) {
		shell_print(sh, "parent's window: listening (parent 0x%08x), %u RX, %u received",
			    (unsigned int)st.parent, (unsigned int)st.rx, (unsigned int)st.got);
	} else {
		shell_print(sh, "parent's window: not listening (%u RX, %u received before)",
			    (unsigned int)st.rx, (unsigned int)st.got);
	}
	return 0;
}

static int cmd_children(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_node *n = node_zephyr_node();
	struct onrp_mac_child_info c;
	char line[240];
	unsigned int i = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	for (;; i++) {
		int err = -EINVAL;

		onrp_node_lock(n);
		if (onrp_node_ft(n) != NULL) {
			err = onrp_mac_child_get(onrp_node_ft(n), i, &c);
		}
		onrp_node_unlock(n);
		if (err != 0) {
			break;
		}
		(void)onrp_mac_child_format(&c, line, sizeof(line));
		shell_print(sh, "%u: %s", i, line);
	}
	shell_print(sh, "%u child(ren)", i);
	return 0;
}

/* The PT associates, or releases and stays out (a bench switch). */
static int assoc(const struct shell *sh, bool on)
{
	struct onrp_node *n = node_zephyr_node();
	struct onrp_mac *pt;
	int err = -ENODEV;

	onrp_node_lock(n);
	pt = onrp_node_pt(n);
	if (pt != NULL && pt->running) {
		err = onrp_mac_pt_assoc_set(pt, on);
	}
	onrp_node_unlock(n);
	if (err) {
		shell_error(sh, err == -ENODEV ? "no member runs here ('mac start')" : "error %d", err);
	}
	return err;
}

static int cmd_release(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "Association Release by random access; no new association");
	return assoc(sh, false);
}

static int cmd_assoc(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	return assoc(sh, true);
}

/* A router's cell changes its channel. */
static int cmd_move(const struct shell *sh, size_t argc, char **argv)
{
	unsigned long ch = argc > 1 ? strtoul(argv[1], NULL, 0) : 0UL;
	int err = onrp_node_channel_move(node_zephyr_node(), (uint16_t)ch);

	if (err) {
		shell_error(sh, "%s (%d)",
			    err == -EALREADY ? "a change is under way" : "no cell runs here", err);
		return err;
	}
	shell_print(sh, "the cell changes its channel (%s): announced now, see the log",
		    ch != 0UL ? "as given" : "the best other one of a scan");
	return 0;
}

/* The node's settings, a copy. */
static void settings(struct onrp_mac_cfg *c)
{
	struct onrp_node *n = node_zephyr_node();

	onrp_node_lock(n);
	*c = n->settings;
	onrp_node_unlock(n);
}

static int cmd_cfg(const struct shell *sh, size_t argc, char **argv)
{
	static struct onrp_mac_cfg c; /* the shell's thread only */
	const char *k;
	int32_t v;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	settings(&c);
	for (unsigned int i = 0; (k = onrp_mac_cfg_key_name(i)) != NULL; i++) {
		if (onrp_mac_cfg_key_get(&c, k, &v) == 0) {
			shell_print(sh, "%-34s %d", k, (int)v);
		}
	}
	return 0;
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	static struct onrp_mac_cfg c;
	const char *why = NULL;
	char *end;
	long v = strtol(argv[2], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[2] == '\0' || *end != '\0') {
		shell_error(sh, "not a number: %s", argv[2]);
		return -EINVAL;
	}
	settings(&c);

	int err = onrp_mac_cfg_key_set(&c, argv[1], (int32_t)v);

	if (err == -ENOENT) {
		shell_error(sh, "unknown key %s ('mac cfg' lists them)", argv[1]);
		return err;
	}
	if (err == 0) {
		err = onrp_node_settings_set(node_zephyr_node(), &c, &why);
	}
	if (err) {
		shell_error(sh, "refused: %s", why ? why : "value out of range");
		return err;
	}
	shell_print(sh, "%s = %ld (radio.channel at the next start)", argv[1], v);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
	mac_cmds, SHELL_CMD(status, NULL, "MAC state and counters", cmd_status),
	SHELL_CMD(start, NULL, "start the node, as the app does", cmd_start),
	SHELL_CMD(stop, NULL, "stop the node", cmd_stop),
	SHELL_CMD(children, NULL, "a router's children and their allocations", cmd_children),
	SHELL_CMD(win, NULL, "its broadcast window and its parent's (an update's pass)", cmd_win),
	SHELL_CMD(release, NULL, "Association Release, stay out", cmd_release),
	SHELL_CMD(assoc, NULL, "associate (again)", cmd_assoc),
	SHELL_CMD_ARG(move, NULL, "[channel]: its cell changes its channel without a break",
		      cmd_move, 1, 1),
	SHELL_CMD_ARG(keys, NULL, "<cipher hex> <integrity hex> | clear: MAC keys, stored",
		      node_sh_cmd_keys, 1, 2),
	SHELL_CMD_ARG(power, NULL, "[battery|mains|default]: a low-power device or not",
		      node_sh_cmd_power, 1, 1),
	SHELL_CMD_ARG(route, NULL, "[on|off|default]: the node may route, from the next restart",
		      node_sh_cmd_route, 1, 1),
	SHELL_CMD_ARG(ignore, NULL, "[<Long RD ID hex>|gateways|off]: a parent never taken (a desk test)",
		      node_sh_cmd_ignore, 1, 1),
	SHELL_CMD_ARG(send, NULL, "<text>: to the backend, on the app's endpoint",
		      node_sh_cmd_send, 2, 18),
	SHELL_CMD_ARG(send-q1, NULL, "<text>: the same with QoS 1", node_sh_cmd_send_q1, 2, 18),
	SHELL_CMD_ARG(send-len, NULL, "<n>: n generated bytes to the backend",
		      node_sh_cmd_send_len, 2, 0),
	SHELL_CMD_ARG(send-to, NULL, "<long_id|all> <text>: to another node, or to all",
		      node_sh_cmd_send_to, 3, 17),
	SHELL_CMD_ARG(send-to-q1, NULL, "<long_id> <text>: the same with QoS 1",
		      node_sh_cmd_send_to_q1, 3, 17),
	SHELL_CMD(cfg, NULL, "the settings by key", cmd_cfg),
	SHELL_CMD_ARG(set, NULL, "<key> <value>: change one key", cmd_set, 3, 0),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(mac, &mac_cmds, "the node: its MAC, keys and data", cmd_status);
