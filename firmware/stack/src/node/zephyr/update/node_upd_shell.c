// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `update` — the update on this member (CONFIG_ONRP_NODE_UPDATE with
 * CONFIG_SHELL; doc/node/update.org, "On the node"):
 *
 *   update                 its state: the control element, the file in
 *                          the store, the transfer and its rate (from its
 *                          parent; to the child it serves, the ones
 *                          waiting), the key (KCV), the image (on test or
 *                          not), the last take
 *   update key <32 hex>    the product's update key, given once by cable:
 *                          stored, shown as its key check value only
 *   update key             its KCV, or none
 *   update key clear       delete it
 *
 * The key is never echoed or logged: its KCV (onrp_ota.py's) is what to
 * compare with the key file's.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/shell/shell.h>

#include "node_upd_priv.h"

static const char *const state_str[] = {"idle", "retrieve", "distribute"};
static const char *const action_str[] = {"none", "distribute", "take into use"};

/* 32 hex digits, an optional 0x in front (as `mac keys`). */
static bool parse_key(const char *s, uint8_t out[UPD_KEY_LEN])
{
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		s += 2;
	}
	if (strlen(s) != 2U * UPD_KEY_LEN) {
		return false;
	}
	for (unsigned int i = 0; i < UPD_KEY_LEN; i++) {
		char byte[3] = {s[2 * i], s[2 * i + 1], '\0'};
		char *end;
		unsigned long v = strtoul(byte, &end, 16);

		if (end != &byte[2]) {
			return false;
		}
		out[i] = (uint8_t)v;
	}
	return true;
}

static void key_line(const struct shell *sh)
{
	uint8_t kcv[UPD_KCV_LEN];

	if (node_upd_key_kcv(kcv) != 0) {
		shell_print(sh, "key      none ('update key <32 hex digits>')");
		return;
	}
	shell_print(sh, "key      KCV %02x%02x%02x", kcv[0], kcv[1], kcv[2]);
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct onrp_ota_status st;
	struct onrp_node *n = node_upd_node();
	uint8_t major, minor, process;
	uint16_t rev, image;
	uint32_t build, left;
	int last;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (n == NULL || onrp_node_update_status(n, &st) != 0) {
		shell_error(sh, "no update on this node");
		return -ENODEV;
	}
	shell_print(sh, "state    %s%s", st.state < ARRAY_SIZE(state_str) ? state_str[st.state] : "?",
		    st.waiting    ? " (waiting: its parent said high load)"
		    : st.started ? " (waiting for its turn at its parent)"
				  : "");
	if (st.has_control) {
		shell_print(sh, "control  process %u, file 0x%04x, %u octets, %s", st.control.process_id,
			    st.control.image_id, st.control.image_len,
			    st.control.action < ARRAY_SIZE(action_str) ? action_str[st.control.action] : "?");
	} else {
		shell_print(sh, "control  none");
	}
	shell_print(sh, "file     %u of %u octets%s%s", st.offset, st.total,
		    st.complete ? ", complete" : "",
		    st.complete ? (st.for_this_device ? ", this device's" : ", another device's") : "");
	if (st.parent != 0U) {
		shell_print(sh, "from     0x%08x, %u octets/s", st.parent, st.rate);
	}
	if (st.child != 0U) {
		shell_print(sh, "serving  0x%08x: %u octets sent, %u octets/s, %u waiting their turn",
			    st.child, st.child_offset, st.rate, st.queue_count);
	}
	shell_print(sh, "served   %u children (%u waited their turn, %u told high load)",
		    st.stats.served, st.stats.queued, st.stats.high_load);
	shell_print(sh, "blocks   in %u, out %u; messages in %u, out %u, bad %u",
		    st.stats.blocks_in, st.stats.blocks_out, st.stats.msg_in, st.stats.msg_out,
		    st.stats.bad);
	key_line(sh);
	if (node_upd_running(&major, &minor, &rev, &build) == 0) {
		shell_print(sh, "image    %u.%u.%u+%u%s", major, minor, rev, build,
			    node_upd_testing(&left) ? ", on test" : "");
		if (node_upd_testing(&left)) {
			shell_print(sh, "         confirmed once its link is up, else back in %u s",
				    left);
		}
	}
	last = node_upd_take_last(&process, &image);
	if (last != 0) {
		shell_print(sh, "last     file 0x%04x (process %u) not taken into use (%d)", image,
			    process, last);
	}
	return 0;
}

static int cmd_key(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t key[UPD_KEY_LEN];
	int err;

	if (argc == 1) {
		key_line(sh);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "clear") == 0) {
		err = node_upd_key_clear();
		if (err != 0) {
			shell_error(sh, "update key not deleted (%d)", err);
			return err;
		}
		shell_print(sh, "update key deleted");
		return 0;
	}
	if (argc != 2 || !parse_key(argv[1], key)) {
		shell_error(sh, "update key <32 hex digits> | clear");
		return -EINVAL;
	}
	err = node_upd_key_set(key);
	memset(key, 0, sizeof(key));
	if (err != 0) {
		shell_error(sh, "update key not stored (%d)", err);
		return err;
	}
	/* Never echo the key: its check value only. */
	uint8_t kcv[UPD_KCV_LEN];

	if (node_upd_key_kcv(kcv) == 0) {
		shell_print(sh, "update key stored, KCV %02x%02x%02x", kcv[0], kcv[1], kcv[2]);
	}
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(update_cmds,
	SHELL_CMD_ARG(key, NULL, "[<32 hex digits> | clear]: the update key (KCV shown)",
		      cmd_key, 1, 1),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(update, &update_cmds, "the software update (doc/node/update.org)",
		   cmd_status);
