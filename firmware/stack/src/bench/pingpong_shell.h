// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * `pp` shell internals, shared by the *_shell.c files of the module (only
 * built with CONFIG_SHELL). Not an API.
 *
 *   pingpong_shell.c       command tree, run control (ping / pong / ft /
 *                          pt / stop)
 *   pingpong_set_shell.c   `pp set …`
 *   pingpong_info_shell.c  stats, info, latency, tbs
 */

#ifndef PINGPONG_SHELL_H_
#define PINGPONG_SHELL_H_

#include <stdbool.h>
#include <stddef.h>

#include <zephyr/shell/shell.h>

/* Number in min..max (any base strtoul takes), else an error message. */
bool pp_sh_parse_ul(const struct shell *sh, const char *s, unsigned long min, unsigned long max,
		    unsigned long *out);

/* ---- pingpong_set_shell.c ------------------------------------------------------ */

int pp_cmd_set_interval(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_beacon(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_offset(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_guard(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_lead(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_mcs(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_power(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_size(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_peer(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_lbt(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_verbose(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_carrier(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_set_mode(const struct shell *sh, size_t argc, char **argv);

/* ---- pingpong_info_shell.c ----------------------------------------------------- */

int pp_cmd_stats(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_info(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_latency(const struct shell *sh, size_t argc, char **argv);
int pp_cmd_tbs(const struct shell *sh, size_t argc, char **argv);

#endif /* PINGPONG_SHELL_H_ */
