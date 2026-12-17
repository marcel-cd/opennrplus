// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `id` — the device's identity (<onrp/node_id.h>, doc/node/identity.org;
 * CONFIG_ONRP_NODE_SHELL):
 *
 *   id                   EUI-64, key fingerprint, serial, hardware model,
 *                        the temporary Long RD ID
 *   id pub               the public key (x || y, no secret): what the lab
 *                        tool registers for a Known node
 *   id serial <serial>   set the serial, once: what the device's label
 *                        says, up to 16 of A-Z, 0-9 and '-'
 *   id renew <eui64>     a new key pair, the serial cleared: a new
 *                        device to the network (the EUI-64 as a check)
 *
 * The private key is never printed. tools/lab parses these lines — keep
 * their form.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/shell/shell.h>
#include <zephyr/sys/util.h>

#include <onrp/node_id.h>

#include "../node_zephyr_priv.h"

/* The key's fingerprint, if the build has the key pair. */
static bool have_fp(char fp[ONRP_NODE_FINGERPRINT_STR_LEN])
{
#if defined(CONFIG_ONRP_NODE_JOIN)
	return onrp_node_id_fingerprint(fp);
#else
	(void)fp;
	return false;
#endif
}

static void print_status(const struct shell *sh)
{
	uint8_t e[ONRP_NODE_EUI64_LEN];
	char es[ONRP_NODE_EUI64_STR_LEN], fp[ONRP_NODE_FINGERPRINT_STR_LEN];
	const char *serial = onrp_node_id_serial();
	const struct onrp_node *n = node_zephyr_node();
	unsigned int hw = n != NULL ? n->cfg.hw_model : 0U;

	onrp_node_id_eui64(e);
	onrp_node_id_eui64_str(e, es);
	if (have_fp(fp)) {
		shell_print(sh, "identity EUI-64 %s key %s serial %s hw %u", es, fp,
			    serial[0] ? serial : "-", hw);
	} else {
		shell_print(sh, "identity EUI-64 %s key none hw %u", es, hw);
	}
	shell_print(sh, "temporary Long RD ID 0x%08x (until the join server gives one)",
		    onrp_node_id_temp_long_id());
}

static int cmd_id(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	print_status(sh);
	return 0;
}

#if defined(CONFIG_ONRP_NODE_JOIN)
/* A label's text: capitals, digits and '-'. */
static bool serial_valid(const char *s)
{
	size_t n = strlen(s);

	if (n == 0U || n > ONRP_NODE_SERIAL_LEN_MAX) {
		return false;
	}
	for (size_t i = 0; i < n; i++) {
		if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '-')) {
			return false;
		}
	}
	return true;
}

static int cmd_pub(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t xy[2 * ONRP_NODE_PUBLIC_KEY_LEN];
	char hex[4 * ONRP_NODE_PUBLIC_KEY_LEN + 1];

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (onrp_node_id_public(xy, &xy[ONRP_NODE_PUBLIC_KEY_LEN]) != 0) {
		shell_error(sh, "id pub: no key pair");
		return -ENOENT;
	}
	(void)bin2hex(xy, sizeof(xy), hex, sizeof(hex));
	shell_print(sh, "identity public %s", hex);
	return 0;
}

static int cmd_serial(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);

	int err = serial_valid(argv[1]) ? onrp_node_id_serial_set(argv[1]) : -EINVAL;

	if (err == -EEXIST) {
		shell_error(sh, "id serial: set already (%s)", onrp_node_id_serial());
	} else if (err == -EINVAL) {
		shell_error(sh, "id serial: 1..%u of [A-Z0-9-]", (unsigned int)ONRP_NODE_SERIAL_LEN_MAX);
	} else if (err) {
		shell_error(sh, "id serial: not stored (%d)", err);
	} else {
		shell_print(sh, "identity serial %s stored", onrp_node_id_serial());
	}
	return err;
}

static int cmd_renew(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t want[ONRP_NODE_EUI64_LEN], have[ONRP_NODE_EUI64_LEN];
	char fp[ONRP_NODE_FINGERPRINT_STR_LEN];

	ARG_UNUSED(argc);
	onrp_node_id_eui64(have);
	if (strlen(argv[1]) != 2U * sizeof(want) ||
	    hex2bin(argv[1], strlen(argv[1]), want, sizeof(want)) != sizeof(want) ||
	    memcmp(want, have, sizeof(want)) != 0) {
		shell_error(sh, "id renew: give this node's EUI-64 ('id')");
		return -EINVAL;
	}

	int err = onrp_node_id_renew();

	if (err || !onrp_node_id_fingerprint(fp)) {
		shell_error(sh, "id renew: failed (%d)", err);
		return err ? err : -EIO;
	}
	shell_print(sh, "identity renewed key %s", fp);
	return 0;
}
#endif

SHELL_STATIC_SUBCMD_SET_CREATE(id_cmds,
#if defined(CONFIG_ONRP_NODE_JOIN)
			       SHELL_CMD(pub, NULL, "the public key (no secret)", cmd_pub),
			       SHELL_CMD_ARG(serial, NULL, "<serial>: set the serial, once",
					     cmd_serial, 2, 0),
			       SHELL_CMD_ARG(renew, NULL,
					     "<eui64>: a new key pair: a new device to the network",
					     cmd_renew, 2, 0),
#endif
			       SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(id, &id_cmds, "the device's identity", cmd_id);
