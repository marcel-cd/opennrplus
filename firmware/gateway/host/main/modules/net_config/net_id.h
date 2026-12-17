// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The Network ID rule (TS 103 636-4 4.2.3.1): a 32-bit Network ID with
 * neither its 24 MSB nor its 8 LSB zero — the 8 LSB are the short Network
 * ID of every physical header, the 24 MSB go in the beacons. Plain C, no
 * ESP-IDF: tested on the PC (test/t_netid.c).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

/* id keeps the rule. */
bool net_id_ok(uint32_t id);

/* A random Network ID that keeps the rule: rnd() drawn until one does
 * (one in 2^8 draws fails it). After 16 failed draws — a random source
 * that is not one — the last draw with a bit set in both parts. */
uint32_t net_id_draw(uint32_t (*rnd)(void));
