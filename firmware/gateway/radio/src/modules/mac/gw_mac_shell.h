// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The `mac` shell commands kept in a file of their own
 * (gw_mac_cfg_shell.c), for the command table in gw_mac_shell.c. Not an
 * API.
 */

#ifndef GW_MAC_SHELL_H_
#define GW_MAC_SHELL_H_

#include <stddef.h>

struct shell;

/* `mac cfg`, `mac set <key> <value>`. */
int gw_mac_shell_cfg(const struct shell *sh, size_t argc, char **argv);
int gw_mac_shell_set(const struct shell *sh, size_t argc, char **argv);
/* For `mac status` while the MAC is down: what the start waits for. */
void gw_mac_shell_waits(const struct shell *sh);
/* ... and with a configuration: the settings the host did not send, at
 * this firmware's values (nothing printed when it sent every one). */
void gw_mac_shell_absent(const struct shell *sh);

#endif /* GW_MAC_SHELL_H_ */
