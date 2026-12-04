// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `id` — the node's identity (identity.h, doc/node/identity.org):
 *
 *   id                   EUI-64, key fingerprint, serial, hardware model,
 *                        the temporary Long RD ID
 *   id pub               the public key (x || y, no secret): what the lab
 *                        tool registers for a Known node
 *   id serial <DNR-...>  set the serial, once
 *   id renew <eui64>     a new key pair, the serial cleared: a new
 *                        device to the network (the EUI-64 as a check)
 *
 * The private key is never printed. firmware/node/tools/lab parses
 * these lines — keep their form.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>

#include "identity.h"

static void print_status(const struct shell *sh)
{
	uint8_t e[IDENTITY_EUI64_LEN];
	char es[IDENTITY_EUI64_STR_LEN], fp[IDENTITY_FP_STR_LEN];
	const char *serial = identity_serial();

	identity_eui64(e);
	identity_eui64_str(e, es);
	if (identity_fingerprint(fp)) {
		shell_print(sh, "identity EUI-64 %s key %s serial %s hw %u", es, fp,
			    serial[0] ? serial : "-", identity_hw_model());
	} else {
		shell_print(sh, "identity EUI-64 %s key none hw %u", es, identity_hw_model());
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

#if defined(CONFIG_ONRP_NODE_IDENTITY_STORE)
static int cmd_pub(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t xy[2 * IDENTITY_KEY_LEN];
	char hex[4 * IDENTITY_KEY_LEN + 1];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (identity_public(xy, &xy[IDENTITY_KEY_LEN]) != 0) {
		shell_error(sh, "id pub: no key pair");
		return -ENOENT;
	}
	(void)bin2hex(xy, sizeof(xy), hex, sizeof(hex));
	shell_print(sh, "identity public %s", hex);
	return 0;
}
#endif

static int cmd_serial(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);

	int err = identity_serial_set(argv[1]);

	if (err == -EEXIST) {
		shell_error(sh, "id serial: set already (%s)", identity_serial());
	} else if (err == -EINVAL) {
		shell_error(sh, "id serial: DNR- and 1..12 of [A-Z0-9]");
	} else if (err) {
		shell_error(sh, "id serial: not stored (%d)", err);
	} else {
		shell_print(sh, "identity serial %s stored", identity_serial());
	}
	return err;
}

static int cmd_renew(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t want[IDENTITY_EUI64_LEN], have[IDENTITY_EUI64_LEN];
	char fp[IDENTITY_FP_STR_LEN];

	ARG_UNUSED(argc);
	identity_eui64(have);
	if (strlen(argv[1]) != 2U * sizeof(want) ||
	    hex2bin(argv[1], strlen(argv[1]), want, sizeof(want)) != sizeof(want) ||
	    memcmp(want, have, sizeof(want)) != 0) {
		shell_error(sh, "id renew: give this node's EUI-64 ('id')");
		return -EINVAL;
	}

	int err = identity_renew();

	if (err || !identity_fingerprint(fp)) {
		shell_error(sh, "id renew: failed (%d)", err);
		return err ? err : -EIO;
	}
	shell_print(sh, "identity renewed key %s", fp);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(id_cmds,
#if defined(CONFIG_ONRP_NODE_IDENTITY_STORE)
			       SHELL_CMD(pub, NULL, "the public key (no secret)", cmd_pub),
#endif
			       SHELL_CMD_ARG(serial, NULL, "<DNR-...>: set the serial, once",
					     cmd_serial, 2, 0),
			       SHELL_CMD_ARG(renew, NULL,
					     "<eui64>: a new key pair: a new device to the network",
					     cmd_renew, 2, 0),
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(id, &id_cmds, "the node's identity (doc/node/identity.org)", cmd_id);
