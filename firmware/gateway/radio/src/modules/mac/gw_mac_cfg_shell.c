// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The `mac` shell commands about the MAC configuration (rule C2,
 * gw_mac_cfg.c) — the host's `!C`, the radio has none of its own:
 *
 *   mac cfg                the configuration by key, or why there is none
 *   mac set <key> <value>  change one key; applies at once and holds
 *                          until the host's next `!C`. The channel comes
 *                          from `!F` (radio.channel is replaced at the
 *                          next start).
 *
 * and, for `mac status`, what a MAC that is down waits for: the network
 * (`!F`), its configuration (`!C`), or both.
 */

#include <errno.h>
#include <stdlib.h>

#include <zephyr/shell/shell.h>

#include <onrp/mac/config.h>

#include "gw_mac.h"
#include "gw_mac_shell.h"
#include "link.h"

/* "none from the host yet", and why the last one failed if one did. */
static void print_missing(const struct shell *sh, const char *missing)
{
	const char *refused = NULL;

	(void)gw_mac_cfg_missing(&refused);
	if (refused != NULL) {
		shell_print(sh, "MAC configuration (`!C`): %s; the last one was refused: %s",
			    missing, refused);
	} else {
		shell_print(sh, "MAC configuration (`!C`): %s", missing);
	}
}

void gw_mac_shell_absent(const struct shell *sh)
{
	const char *first = NULL;
	unsigned int n = gw_mac_cfg_absent(&first);

	if (n != 0U) {
		shell_print(sh, "MAC configuration (`!C`): %u setting(s) the host does not send "
				"(%s%s): this firmware's values — update the host",
			    n, first, n > 1U ? ", ..." : "");
	}
}

void gw_mac_shell_waits(const struct shell *sh)
{
	const char *missing = gw_mac_cfg_missing(NULL);
	bool net = link_net_cfg_get(NULL);

	shell_print(sh, "MAC down");
	if (!net) {
		shell_print(sh, "network (`!F`): %s — 'link cfg'",
			    link_net_cfg_received() ? "not usable (a zero ID or key)"
						    : "none from the host yet");
	}
	if (missing != NULL) {
		print_missing(sh, missing);
	}
	if (net && missing == NULL) {
		shell_print(sh, "`!F` and `!C` are there: the radio is not up, or the start "
				"failed (the log)");
	}
}

int gw_mac_shell_cfg(const struct shell *sh, size_t argc, char **argv)
{
	const char *missing = gw_mac_cfg_missing(NULL);
	const char *k;
	int32_t v;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (missing != NULL) {
		print_missing(sh, missing);
		return 0;
	}
	gw_mac_shell_absent(sh);
	for (unsigned int i = 0; (k = onrp_mac_cfg_key_name(i)) != NULL; i++) {
		if (gw_mac_cfg_key_get(k, &v) == 0) {
			shell_print(sh, "%-34s %d", k, (int)v);
		}
	}
	return 0;
}

int gw_mac_shell_set(const struct shell *sh, size_t argc, char **argv)
{
	const char *why = NULL;
	char *end;
	long v = strtol(argv[2], &end, 0);

	ARG_UNUSED(argc);
	if (*argv[2] == '\0' || *end != '\0') {
		shell_error(sh, "not a number: %s", argv[2]);
		return -EINVAL;
	}

	int err = gw_mac_cfg_key_set(argv[1], (int32_t)v, &why);

	if (err == -ENOENT) {
		shell_error(sh, "unknown key %s ('mac cfg' lists them)", argv[1]);
		return err;
	}
	if (err) {
		shell_error(sh, "refused: %s", why ? why : "value out of range");
		return err;
	}
	shell_print(sh, "%s = %ld (until the host's next `!C`)", argv[1], v);
	return 0;
}
