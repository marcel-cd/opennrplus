// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   update.h
 * @brief  Node update files at the gateway host (plan 7.1c, TS 103 874-4).
 *
 * The gateway is the first parent of the standard's update (rule O1,
 * doc/node/update.org): its radio serves the files to its children, the
 * host keeps them. Here:
 *
 *   update_store.c  the `update` partition: two slots, a table in NVS
 *   update_rx.c     a file from the cloud (tb/<gw>/update/file) piece by
 *                   piece into a slot, checked (length, image ID)
 *   update_ctl.c    the OTA Control Element from the cloud
 *                   (tb/<gw>/update/control), kept, to the radio's CDD
 *   update_link.c   the host link's `U` frames: the radio reads blocks of
 *                   a file, gets the control element
 */
#pragma once

#include "esp_err.h"

esp_err_t update_init(void);
