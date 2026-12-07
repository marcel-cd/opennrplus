// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * `mac` shell internals, shared by the *_shell.c files of the module
 * (only built with CONFIG_SHELL). Not an API.
 *
 *   node_mac_shell.c       command tree, roles, data, status, configuration
 *   node_mac_keys_shell.c  `mac keys …`, `mac auto …`, the keys line of
 *                          `mac status`
 *   node_data_shell.c      `mac send …`, `mac send-len …`, `mac report`
 */

#ifndef NODE_MAC_SHELL_H_
#define NODE_MAC_SHELL_H_

#include <stddef.h>

#include <zephyr/shell/shell.h>

int node_mac_cmd_keys(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_auto(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_power(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_route(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_ignore(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_move(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_send_q1(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_event(const struct shell *sh, size_t argc, char **argv);
/* node_data_shell.c */
int node_mac_cmd_send(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_send_len(const struct shell *sh, size_t argc, char **argv);
int node_mac_cmd_report(const struct shell *sh, size_t argc, char **argv);

/* One line: the keys' check values, stored or not, autostart. */
void node_mac_sh_keys_status(const struct shell *sh);

#endif /* NODE_MAC_SHELL_H_ */
