// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Zephyr's <zephyr/logging/log.h> for an app in the simulator: a line of
 * the app's log becomes an event of the simulator ("app"), with its node,
 * level and module (src/app_log.c). A module's level as on the node: the
 * second word of LOG_MODULE_REGISTER(), else CONFIG_LOG_DEFAULT_LEVEL.
 */

#ifndef SIM_ZEPHYR_LOGGING_LOG_H_
#define SIM_ZEPHYR_LOGGING_LOG_H_

#include <stddef.h>

#define LOG_LEVEL_NONE 0
#define LOG_LEVEL_ERR  1
#define LOG_LEVEL_WRN  2
#define LOG_LEVEL_INF  3
#define LOG_LEVEL_DBG  4

#ifndef CONFIG_LOG_DEFAULT_LEVEL
#define CONFIG_LOG_DEFAULT_LEVEL LOG_LEVEL_INF
#endif

void z_sim_log(int level, const char *module, const char *fmt, ...)
	__attribute__((format(printf, 3, 4)));
void z_sim_log_hex(int level, const char *module, const void *data, size_t len,
		   const char *what);

#define Z_SIM_LOG_LVL(...)              Z_SIM_LOG_LVL_(__VA_ARGS__, CONFIG_LOG_DEFAULT_LEVEL, 0)
#define Z_SIM_LOG_LVL_(name, lvl, ...)  lvl

#define LOG_MODULE_REGISTER(...)                                                            \
	__attribute__((unused)) static const char *const z_sim_log_module =                 \
		Z_SIM_LOG_NAME(__VA_ARGS__, 0);                                             \
	__attribute__((unused)) static const int z_sim_log_level = Z_SIM_LOG_LVL(__VA_ARGS__)
#define LOG_MODULE_DECLARE(...)    LOG_MODULE_REGISTER(__VA_ARGS__)
#define Z_SIM_LOG_NAME(name, ...)  #name

#define Z_SIM_LOG(lvl, ...)                                                                 \
	do {                                                                                \
		if ((lvl) <= z_sim_log_level) {                                             \
			z_sim_log((lvl), z_sim_log_module, __VA_ARGS__);                    \
		}                                                                           \
	} while (0)
#define Z_SIM_LOG_HEX(lvl, data, len, what)                                                 \
	do {                                                                                \
		if ((lvl) <= z_sim_log_level) {                                             \
			z_sim_log_hex((lvl), z_sim_log_module, (data), (len), (what));      \
		}                                                                           \
	} while (0)

#define LOG_ERR(...) Z_SIM_LOG(LOG_LEVEL_ERR, __VA_ARGS__)
#define LOG_WRN(...) Z_SIM_LOG(LOG_LEVEL_WRN, __VA_ARGS__)
#define LOG_INF(...) Z_SIM_LOG(LOG_LEVEL_INF, __VA_ARGS__)
#define LOG_DBG(...) Z_SIM_LOG(LOG_LEVEL_DBG, __VA_ARGS__)

#define LOG_HEXDUMP_ERR(d, l, w) Z_SIM_LOG_HEX(LOG_LEVEL_ERR, d, l, w)
#define LOG_HEXDUMP_WRN(d, l, w) Z_SIM_LOG_HEX(LOG_LEVEL_WRN, d, l, w)
#define LOG_HEXDUMP_INF(d, l, w) Z_SIM_LOG_HEX(LOG_LEVEL_INF, d, l, w)
#define LOG_HEXDUMP_DBG(d, l, w) Z_SIM_LOG_HEX(LOG_LEVEL_DBG, d, l, w)

#define LOG_PANIC() do { } while (0)

#endif /* SIM_ZEPHYR_LOGGING_LOG_H_ */
