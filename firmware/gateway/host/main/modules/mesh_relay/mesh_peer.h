// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file mesh_peer.h
 * @brief Messages between nodes under different gateways (rule D2): the
 *        radio's `N` / `W` to the cloud, held while it is out of reach
 *        (mesh_peer.c); the cloud's to the radio as `T` / `W`
 *        (mesh_peer_down.c).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "mesh_relay.h"
#include "peer_frame.h"

/** Set up; mesh_relay_init() calls it. */
void mesh_peer_init(void);

/** A word for a sender under this gateway, as `W` to the radio. */
esp_err_t mesh_peer_word_to_radio(uint32_t to, uint16_t num, bool delivered, uint32_t life_ms);

/** The cloud's messages and words for this gateway: subscribed once enrolled. */
void mesh_peer_down_subscribe(void);
