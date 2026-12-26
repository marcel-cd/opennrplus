// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The first 128 KB of a gateway's flash in memory, behind ESP-IDF's
 * esp_partition functions: a write only clears bits, a sector is erased as
 * a whole, and the power can go in the middle of either. ESP-IDF's own NVS
 * runs on it. A start of the gateway is a process of its own (NVS keeps
 * its state in RAM); the flash stays.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SIM_SIZE 0x20000U
#define SIM_CUT  99 /* what sim_start() returns after a power loss */

extern uint8_t *sim_flash;

void sim_init(void);
/* The partition table has the line "nodes", or another partition there. */
extern bool sim_table_nodes, sim_table_other;
/* One start of the gateway: run(arg) in a process of its own; what it
 * returns, SIM_CUT when the power went at write or erase number cut_at
 * (1: the first; 0: never), 98 for a crash. */
int sim_start(int (*run)(void *arg), void *arg, unsigned int cut_at);
/* The next init of "nodes" finds what NVS cannot open: its pages all in
 * use by a format of the future. */
void sim_damage_nodes(void);
