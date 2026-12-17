// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac keys` — the MAC security mode 1 keys given by hand (S1): a bench
 * network without a join (doc/stack/mac.org, "Bench setup").
 *
 *   mac keys <cipher> <integrity>  32 hex digits each (optional 0x), as
 *                          in the host's `!F`; taken at once and stored
 *   mac keys clear         delete them (flash and RAM)
 *   mac keys               their key check values
 *
 * The keys are never echoed: the key check value (KCV, the first 3 bytes
 * of AES-128(key, 0^128) per key) is what to compare with the gateway.
 * A started node with keys is a node of that network: it does not join.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/node_net.h>

#include "node_shell_priv.h"

/* 32 hex digits, an optional 0x in front (as the host's radio-net). */
static bool parse_key(const char *s, uint8_t out[16])
{
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		s += 2;
	}
	return strlen(s) == 32U && hex2bin(s, 32, out, 16) == 16U;
}

/* The pair the node seals with. */
static bool sealing(struct onrp_node_key_info *k)
{
	for (unsigned int i = 0; onrp_node_keys_info(node_zephyr_node(), i, k) == 0; i++) {
		if (k->seals) {
			return true;
		}
	}
	return false;
}

void node_sh_keys_status(const struct shell *sh)
{
	struct onrp_node_key_info k;

	if (!sealing(&k)) {
		shell_print(sh, "keys none ('mac keys', or a join)");
		return;
	}
	shell_print(sh, "keys KCV %02x%02x%02x/%02x%02x%02x (cipher/integrity), Key Index %u, %s",
		    k.kcv_cipher[0], k.kcv_cipher[1], k.kcv_cipher[2], k.kcv_integrity[0],
		    k.kcv_integrity[1], k.kcv_integrity[2], k.key_index,
		    IS_ENABLED(CONFIG_ONRP_NODE_STORE) ? "stored" : "RAM only");
}

/* One pair under Key Index 0 alone: seal with it, forget the rest. */
static int keys_set(const struct shell *sh, const char *cipher, const char *integrity)
{
	struct onrp_node *n = node_zephyr_node();
	uint8_t c[16], k[16];
	bool parsed = parse_key(cipher, c) && parse_key(integrity, k);
	int err = parsed ? onrp_node_keys_set(n, 0, c, k) : -EINVAL;

	memset(c, 0, sizeof(c));
	memset(k, 0, sizeof(k));
	if (!parsed) {
		shell_error(sh, "keys: 32 hex digits each (cipher, then integrity)");
		return err;
	}
	err = err ? err : onrp_node_keys_use(n, 0);
	for (uint8_t i = 1; err == 0 && i < 4U; i++) {
		(void)onrp_node_keys_drop(n, i); /* -ENOENT: none there */
	}
	if (err) {
		shell_error(sh, "keys refused (%d)", err);
		return err;
	}
	node_sh_keys_status(sh); /* never the keys: their check values */
	return 0;
}

int node_sh_cmd_keys(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 1) {
		node_sh_keys_status(sh);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "clear") == 0) {
		int err = onrp_node_keys_clear(node_zephyr_node());

		if (err) {
			shell_error(sh, err == -EBUSY ? "the node runs: 'mac stop' first"
						      : "MAC keys not deleted (%d)", err);
			return err;
		}
		shell_print(sh, "MAC keys deleted");
		return 0;
	}
	if (argc != 3) {
		shell_error(sh, "mac keys <cipher hex> <integrity hex> | clear");
		return -EINVAL;
	}
	return keys_set(sh, argv[1], argv[2]);
}
