// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `join` — the node's join (<onrp/node_join.h>, doc/join/protocol.org;
 * CONFIG_ONRP_NODE_SHELL):
 *
 *   join           the network joined (ID, Long RD ID, pinned key), a
 *                  running join's state, the next one without a network
 *   join start     a join now (onrp_node_join())
 *   join stop      the running join ends, and the node's own looking
 *                  until `join start` or a restart
 *   join forget    leave the network: keys, IDs, pinned key; the node
 *                  then looks for one again
 */

#include <errno.h>

#include <zephyr/shell/shell.h>

#include <onrp/join/pledge.h>
#include <onrp/node_join.h>

#include "../node_zephyr_priv.h"

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_node_join_info i;
	enum onrp_pledge_state st;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	onrp_node_join_info(node_zephyr_node(), &i);
	st = (enum onrp_pledge_state)i.state;
	if (i.joined) {
		shell_print(sh, "join: network 0x%08x, Long RD ID 0x%04x, the network's key %s",
			    i.network_id, i.long_id, i.network_fingerprint);
	} else {
		shell_print(sh, "join: no network");
	}
	if (i.searching) {
		shell_print(sh, "join running: searching a network that announces joining, %u s "
				"left, %u excluded", (unsigned int)i.search_left_s, i.excluded);
	} else if (i.running) {
		shell_print(sh, "join running: %s", onrp_pledge_state_str(st));
	} else if (st == ONRP_PLEDGE_FAILED || st == ONRP_PLEDGE_REFUSED) {
		shell_print(sh, "last join: %s (%d)", onrp_pledge_state_str(st), i.error);
	}
	if (!i.joined && !i.running) {
		if (i.retry_in_s != 0U) {
			shell_print(sh, "next join in %u s (no network: it looks by itself)",
				    (unsigned int)i.retry_in_s);
		} else {
			shell_print(sh, "no join planned: 'join start'");
		}
	}
	shell_print(sh, "join thread stack never used: %u B", (unsigned int)i.stack_unused);
	return 0;
}

static int cmd_start(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	int err = onrp_node_join(node_zephyr_node());

	shell_print(sh, err == 0 ? "join: starting"
		    : err == -EALREADY ? "join: one runs already"
				       : "join: not now (%d)", err);
	return 0;
}

static int cmd_stop(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	onrp_node_join_stop(node_zephyr_node());
	shell_print(sh, "join: stopping; none starts by itself until 'join start' or a restart");
	return 0;
}

static int cmd_forget(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	int err = onrp_node_leave(node_zephyr_node());

	if (err) {
		shell_error(sh, "join forget: %d%s", err, err == -EBUSY ? " (join stop first)" : "");
		return err;
	}
	shell_print(sh, "join: the network forgotten");
	(void)onrp_node_start(node_zephyr_node()); /* without one: it looks again */
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(join_cmds,
			       SHELL_CMD(start, NULL, "join a network now", cmd_start),
			       SHELL_CMD(stop, NULL, "end the running join, look no more",
					 cmd_stop),
			       SHELL_CMD(forget, NULL, "leave the network: keys, IDs, pinned key",
					 cmd_forget),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(join, &join_cmds, "the network this node joined", cmd_status);
