// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Between keys_world.c (the flash, the nodes, a start of the gateway) and
 * keys_store.c, keys_stub.c (what the firmware's files call). */

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

/* keys_world.c: a write to the flash is about to be made; false: it fails. */
bool stub_write(void);
/* The key's place in W->flash, -1: none. */
int stub_flash_at(const char *key);
esp_err_t stub_flash_set(const char *key, const void *v, size_t len);

/* keys_store.c: the time goes on and the timer fires; the events on the
 * bus are handled. keys_stub.c: the join server is up; the cloud takes the
 * reports. */
void stub_tick(int s);
void stub_bus(void);
void stub_up(void);
void stub_cloud(void);
