// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file gw_settings.h
 * @brief What the gateway was built with, to the cloud (plan 4.10b,
 *        doc/stack/settings.org): the radio's `!S` parts and the host's,
 *        retained on tb/<gw>/gw/settings.
 */

#pragma once

#include "esp_err.h"

/** Takes the radio's `!S` parts (slip_bridge). */
esp_err_t gw_settings_init(void);
