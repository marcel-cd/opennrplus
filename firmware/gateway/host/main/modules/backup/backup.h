// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file   backup.h
 * @brief  The network's backup (doc/gateway/network-owner.org, Backup):
 *         what must survive a dead gateway host — the Network ID, the
 *         sink's Long RD ID, the nodes' block, the join key, the admitted
 *         nodes (backup_codec.h) — in a file a passphrase opens
 *         (backup_crypt.h). Downloaded and restored on the setup page.
 *         Not the MAC keys or the join records: a board that restores it
 *         makes new keys, and every node joins again by itself (K2) with
 *         its old Long RD ID.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* The file of the network as it is now, for this passphrase (1 ..
 * BACKUP_PASS_MAX octets): *file malloc'd and NUL-terminated (the
 * caller frees it), *len without the NUL. Takes seconds (PBKDF2, 50 000
 * iterations). ESP_OK; ESP_ERR_INVALID_STATE no network stored;
 * ESP_ERR_INVALID_ARG the passphrase empty or too long; ESP_ERR_NO_MEM;
 * ESP_FAIL the crypto failed. */
esp_err_t backup_make(const char *pass, char **file, size_t *len);

/* The file of the last backup_make() was downloaded: the registry's
 * changes it holds are noted (NVS). */
void backup_downloaded(void);

/* The registry's changes — admissions and removals — the last download
 * lacks, into *n. false: none was downloaded yet. */
bool backup_unsaved(uint32_t *n);

/* A file back: the network as the gateway's own (net_config_adopt(): new
 * MAC keys at Key Index 0, the radio starts it again, role OWNER), its
 * nodes into the registry with their Long RD IDs. Only on a gateway
 * without nodes. *network_id and *nodes what it restored. ESP_OK;
 * ESP_ERR_INVALID_STATE the registry has nodes; ESP_ERR_NOT_FINISHED a
 * new firmware is on trial (try again when that is over); ESP_ERR_INVALID_ARG no
 * backup file, or a network in it out of its range; ESP_ERR_INVALID_CRC
 * the passphrase does not open it, or it was changed; ESP_ERR_NO_MEM;
 * ESP_FAIL. */
esp_err_t backup_restore(const char *file, size_t len, const char *pass, uint32_t *network_id,
			 unsigned int *nodes);
