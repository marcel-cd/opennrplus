// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `id` — the node's identity (identity.h, doc/node/identity.md):
 *
 *   id                         EUI-64, serial, hardware model, PSK check
 *                              value; without one the chip's EUI-64
 *   id set <eui64> <serial> <psk>
 *                              write it once (the lab tool, with the
 *                              shell echo off): 16 and 64 hex digits
 *   id erase <eui64>           delete it; the EUI-64 as a check
 *
 * The PSK is never printed; the lab tool compares the check value.
 * The lines are parsed by firmware/node/tools/lab — keep their form.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>

#include "identity.h"

static bool parse_hex(const char *s, uint8_t *out, size_t len)
{
	return strlen(s) == 2U * len && hex2bin(s, 2U * len, out, len) == len;
}

static void print_status(const struct shell *sh)
{
	uint8_t e[IDENTITY_EUI64_LEN];
	char es[IDENTITY_EUI64_STR_LEN], check[IDENTITY_CHECK_STR_LEN];

	identity_eui64(e);
	identity_eui64_str(e, es);
	if (identity_have() && identity_psk_check(check)) {
		shell_print(sh, "identity EUI-64 %s serial %s hw %u psk-check %s", es,
			    identity_serial(), identity_hw_model(), check);
	} else {
		shell_print(sh, "identity none chip-EUI-64 %s hw %u", es, identity_hw_model());
	}
	shell_print(sh, "temporary Long RD ID 0x%08x (until the join server gives one)",
		    identity_temp_long_id());
}

static int cmd_id(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	print_status(sh);
	return 0;
}

static int cmd_set(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t e[IDENTITY_EUI64_LEN], psk[IDENTITY_PSK_LEN];
	char check[IDENTITY_CHECK_STR_LEN];
	int err = -EINVAL;

	ARG_UNUSED(argc);
	if (!parse_hex(argv[1], e, sizeof(e))) {
		shell_error(sh, "id set: EUI-64 must be 16 hex digits");
		return -EINVAL;
	}
	if (parse_hex(argv[3], psk, sizeof(psk))) {
		err = identity_set(e, argv[2], psk);
	} else {
		shell_error(sh, "id set: PSK must be 64 hex digits");
	}
	memset(psk, 0, sizeof(psk));
	if (err == -EEXIST) {
		shell_error(sh, "id set: an identity is stored ('id erase <eui64>' first)");
	} else if (err == -ENOTSUP) {
		shell_error(sh, "id set: no flash store in this build");
	} else if (err == -EINVAL) {
		shell_error(sh, "id set: invalid EUI-64 (unicast, not all 0 or 1) or serial (DNR-[A-Z0-9]{1,12})");
	} else if (err) {
		shell_error(sh, "id set: not stored (%d)", err);
	} else if (identity_psk_check(check)) {
		shell_print(sh, "identity stored psk-check %s", check);
		print_status(sh);
	}
	return err;
}

static int cmd_erase(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t want[IDENTITY_EUI64_LEN], have[IDENTITY_EUI64_LEN];

	ARG_UNUSED(argc);
	if (!identity_have()) {
		shell_error(sh, "id erase: no identity stored");
		return -ENOENT;
	}
	identity_eui64(have);
	if (!parse_hex(argv[1], want, sizeof(want)) || memcmp(want, have, sizeof(have)) != 0) {
		shell_error(sh, "id erase: give the stored EUI-64 ('id')");
		return -EINVAL;
	}

	int err = identity_erase();

	if (err) {
		shell_error(sh, "id erase: failed (%d)", err);
		return err;
	}
	shell_print(sh, "identity erased");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(id_cmds,
			       SHELL_CMD_ARG(set, NULL,
					     "<eui64> <serial> <psk>: write the identity once (lab tool)",
					     cmd_set, 4, 0),
			       SHELL_CMD_ARG(erase, NULL, "<eui64>: delete it", cmd_erase, 2, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(id, &id_cmds, "the node's identity (doc/node/identity.md)", cmd_id);
