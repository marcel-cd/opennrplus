// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The node's shell commands, their files among themselves
 * (CONFIG_ONRP_NODE_SHELL; node_mac_shell.c has the `mac` tree). */

#ifndef ONRP_NODE_SHELL_PRIV_H_
#define ONRP_NODE_SHELL_PRIV_H_

#include <zephyr/shell/shell.h>

#include <onrp/node.h>

#include "../node_zephyr_priv.h"

/* node_mac_shell_keys.c: `mac keys`; the keys' line of `mac status`. */
int node_sh_cmd_keys(const struct shell *sh, size_t argc, char **argv);
void node_sh_keys_status(const struct shell *sh);
/* node_mac_shell_send.c: `mac send`, `send-q1`, `send-len`. */
int node_sh_cmd_send(const struct shell *sh, size_t argc, char **argv);
int node_sh_cmd_send_q1(const struct shell *sh, size_t argc, char **argv);
int node_sh_cmd_send_len(const struct shell *sh, size_t argc, char **argv);
/* node_mac_shell_send.c: `mac send-to`, `send-to-q1` (another node, or all). */
int node_sh_cmd_send_to(const struct shell *sh, size_t argc, char **argv);
int node_sh_cmd_send_to_q1(const struct shell *sh, size_t argc, char **argv);
/* node_bench.c: `mac power`, `mac route`, `mac ignore`. */
int node_sh_cmd_power(const struct shell *sh, size_t argc, char **argv);
int node_sh_cmd_route(const struct shell *sh, size_t argc, char **argv);
int node_sh_cmd_ignore(const struct shell *sh, size_t argc, char **argv);

#endif /* ONRP_NODE_SHELL_PRIV_H_ */
